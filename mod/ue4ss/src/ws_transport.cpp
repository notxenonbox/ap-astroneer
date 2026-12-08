#include "ws_transport.hpp"

#ifndef AP_ASTRONEER_VERSION
#define AP_ASTRONEER_VERSION "dev"
#endif

#include <algorithm>
#include <cctype>
#include <cstring>
#include <random>
#include <sstream>
#include <vector>

#include "miniz.h"

#if defined(_WIN32)
#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <schannel.h>
#include <security.h>
#include <sspi.h>
#endif

namespace ap_astroneer {

#if defined(_WIN32)

namespace {

constexpr int kConnectTimeoutMs = 8000;
constexpr int kHandshakeTimeoutMs = 10000;
constexpr std::size_t kMaxMessageBytes = 64u * 1024u * 1024u;

std::wstring widen(const std::string& s) {
    if (s.empty()) {
        return {};
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string hex_status(const char* what, long status) {
    std::ostringstream oss;
    oss << what << " failed (0x" << std::hex << static_cast<unsigned long>(status) << ")";
    return oss.str();
}

std::string wsa_error(const char* what) {
    std::ostringstream oss;
    oss << what << " failed (WSA error " << WSAGetLastError() << ")";
    return oss.str();
}

std::string base64(const unsigned char* data, std::size_t len) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t i = 0; i < len; i += 3) {
        const std::uint32_t b = (static_cast<std::uint32_t>(data[i]) << 16) |
                                (i + 1 < len ? static_cast<std::uint32_t>(data[i + 1]) << 8 : 0u) |
                                (i + 2 < len ? static_cast<std::uint32_t>(data[i + 2]) : 0u);
        out.push_back(tbl[(b >> 18) & 63]);
        out.push_back(tbl[(b >> 12) & 63]);
        out.push_back(i + 1 < len ? tbl[(b >> 6) & 63] : '=');
        out.push_back(i + 2 < len ? tbl[b & 63] : '=');
    }
    return out;
}

// Waits until the socket is readable (or writable). Returns 1 ready, 0 timeout, -1 error.
int wait_socket(SOCKET s, bool for_write, int timeout_ms) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    timeval tv{};
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    const int r = select(0, for_write ? nullptr : &set, for_write ? &set : nullptr, nullptr, &tv);
    return r == SOCKET_ERROR ? -1 : (r > 0 ? 1 : 0);
}

} // namespace

struct WsConnection::Impl {
    bool wsa_started = false;
    SOCKET sock = INVALID_SOCKET;

    bool tls = false;
    CredHandle cred{};
    CtxtHandle ctx{};
    bool have_cred = false;
    bool have_ctx = false;
    SecPkgContext_StreamSizes sizes{};

    std::string enc_in;    // raw TLS records not yet decrypted
    std::string plain_in;  // decrypted (or plain) bytes not yet parsed as frames
    std::string fragment;  // continuation-frame assembly
    bool fragment_active = false;
    bool fragment_compressed = false;
    bool fragment_is_text = false;

    // permessage-deflate (RFC 7692). Only incoming messages are compressed: the client may send
    // uncompressed frames even when the extension is active.
    bool deflate = false;             // negotiated in the upgrade response
    bool server_no_takeover = false;  // server resets its compression context per message
    mz_stream inflater{};
    bool inflater_ready = false;

    std::mutex out_mutex;
    std::deque<std::string> out_queue;
    std::mt19937 rng{std::random_device{}()};
    bool open = false;

    // ---- socket + TLS primitives ----

    bool send_all_raw(const char* data, std::size_t len, std::string& err) {
        while (len > 0) {
            const int n = ::send(sock, data, static_cast<int>(std::min<std::size_t>(len, 1 << 20)), 0);
            if (n == SOCKET_ERROR) {
                if (WSAGetLastError() == WSAEWOULDBLOCK) {
                    if (wait_socket(sock, true, 5000) <= 0) {
                        err = "send timed out";
                        return false;
                    }
                    continue;
                }
                err = wsa_error("send");
                return false;
            }
            data += n;
            len -= static_cast<std::size_t>(n);
        }
        return true;
    }

    bool send_bytes(const char* data, std::size_t len, std::string& err) {
        if (!tls) {
            return send_all_raw(data, len, err);
        }
        while (len > 0) {
            const std::size_t chunk = std::min<std::size_t>(len, sizes.cbMaximumMessage);
            std::vector<char> buf(sizes.cbHeader + chunk + sizes.cbTrailer);
            std::memcpy(buf.data() + sizes.cbHeader, data, chunk);
            SecBuffer bufs[4]{};
            bufs[0] = {sizes.cbHeader, SECBUFFER_STREAM_HEADER, buf.data()};
            bufs[1] = {static_cast<unsigned long>(chunk), SECBUFFER_DATA, buf.data() + sizes.cbHeader};
            bufs[2] = {sizes.cbTrailer, SECBUFFER_STREAM_TRAILER, buf.data() + sizes.cbHeader + chunk};
            bufs[3] = {0, SECBUFFER_EMPTY, nullptr};
            SecBufferDesc desc{SECBUFFER_VERSION, 4, bufs};
            const SECURITY_STATUS st = EncryptMessage(&ctx, 0, &desc, 0);
            if (st != SEC_E_OK) {
                err = hex_status("EncryptMessage", st);
                return false;
            }
            const std::size_t total = bufs[0].cbBuffer + bufs[1].cbBuffer + bufs[2].cbBuffer;
            if (!send_all_raw(buf.data(), total, err)) {
                return false;
            }
            data += chunk;
            len -= chunk;
        }
        return true;
    }

    // Reads once from the socket (waiting up to timeout_ms) and appends usable bytes to plain_in.
    // Returns 1 data added (possibly 0 bytes if a TLS record is incomplete), 0 timeout, -1 closed, -2 error.
    int read_some(int timeout_ms, std::string& err) {
        const int ready = wait_socket(sock, false, timeout_ms);
        if (ready == 0) {
            return 0;
        }
        if (ready < 0) {
            err = wsa_error("select");
            return -2;
        }
        char buf[16384];
        const int n = ::recv(sock, buf, sizeof(buf), 0);
        if (n == 0) {
            return -1;
        }
        if (n == SOCKET_ERROR) {
            if (WSAGetLastError() == WSAEWOULDBLOCK) {
                return 1;
            }
            err = wsa_error("recv");
            return -2;
        }
        if (!tls) {
            plain_in.append(buf, static_cast<std::size_t>(n));
            return 1;
        }
        enc_in.append(buf, static_cast<std::size_t>(n));
        return decrypt_pending(err) ? 1 : -2;
    }

    bool decrypt_pending(std::string& err) {
        while (!enc_in.empty()) {
            SecBuffer bufs[4]{};
            bufs[0] = {static_cast<unsigned long>(enc_in.size()), SECBUFFER_DATA, enc_in.data()};
            bufs[1] = {0, SECBUFFER_EMPTY, nullptr};
            bufs[2] = {0, SECBUFFER_EMPTY, nullptr};
            bufs[3] = {0, SECBUFFER_EMPTY, nullptr};
            SecBufferDesc desc{SECBUFFER_VERSION, 4, bufs};
            const SECURITY_STATUS st = DecryptMessage(&ctx, &desc, 0, nullptr);
            if (st == SEC_E_INCOMPLETE_MESSAGE) {
                return true;  // need more bytes
            }
            if (st == SEC_I_CONTEXT_EXPIRED) {
                enc_in.clear();
                return true;  // peer sent close_notify; the socket close will follow
            }
            if (st != SEC_E_OK) {
                err = hex_status("DecryptMessage", st);
                return false;
            }
            std::string extra;
            for (auto& b : bufs) {
                if (b.BufferType == SECBUFFER_DATA && b.cbBuffer > 0) {
                    plain_in.append(static_cast<const char*>(b.pvBuffer), b.cbBuffer);
                } else if (b.BufferType == SECBUFFER_EXTRA && b.cbBuffer > 0) {
                    extra.assign(enc_in.data() + (enc_in.size() - b.cbBuffer), b.cbBuffer);
                }
            }
            enc_in.swap(extra);
        }
        return true;
    }

    bool tcp_connect(const std::string& host, std::uint16_t port, const std::function<bool()>& aborted,
                     std::string& err) {
        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;
        addrinfo* res = nullptr;
        const std::string port_str = std::to_string(port);
        if (getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res) != 0 || res == nullptr) {
            err = "Could not resolve " + host + " (WSA error " + std::to_string(WSAGetLastError()) + ")";
            return false;
        }
        err = "connect to " + host + ":" + port_str + " failed";
        for (addrinfo* ai = res; ai != nullptr; ai = ai->ai_next) {
            SOCKET s = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
            if (s == INVALID_SOCKET) {
                continue;
            }
            u_long nonblock = 1;
            ioctlsocket(s, FIONBIO, &nonblock);
            const int r = ::connect(s, ai->ai_addr, static_cast<int>(ai->ai_addrlen));
            bool ok = (r == 0);
            if (!ok && WSAGetLastError() == WSAEWOULDBLOCK) {
                for (int waited = 0; waited < kConnectTimeoutMs && !aborted(); waited += 250) {
                    const int w = wait_socket(s, true, 250);
                    if (w != 0) {
                        int so_err = 0;
                        int so_len = sizeof(so_err);
                        getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &so_len);
                        ok = (w > 0 && so_err == 0);
                        if (!ok) {
                            err = "connect to " + host + ":" + port_str + " failed (WSA error " +
                                  std::to_string(so_err) + ")";
                        }
                        break;
                    }
                }
            }
            if (ok) {
                BOOL nodelay = TRUE;
                setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
                sock = s;  // stays non-blocking; all waits go through select()
                freeaddrinfo(res);
                return true;
            }
            closesocket(s);
            if (aborted()) {
                break;
            }
        }
        freeaddrinfo(res);
        return false;
    }

    bool tls_handshake(const std::string& host, const std::function<bool()>& aborted, std::string& err) {
        SCHANNEL_CRED sc{};
        sc.dwVersion = SCHANNEL_CRED_VERSION;
        // TLS 1.2 keeps SChannel's record handling simple (no TLS 1.3 post-handshake messages).
        sc.grbitEnabledProtocols = SP_PROT_TLS1_2_CLIENT;
        sc.dwFlags = SCH_CRED_AUTO_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS;
        TimeStamp expiry{};
        SECURITY_STATUS st = AcquireCredentialsHandleW(nullptr, const_cast<wchar_t*>(UNISP_NAME_W),
                                                       SECPKG_CRED_OUTBOUND, nullptr, &sc, nullptr, nullptr,
                                                       &cred, &expiry);
        if (st != SEC_E_OK) {
            err = hex_status("AcquireCredentialsHandle", st);
            return false;
        }
        have_cred = true;

        const DWORD req = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                          ISC_REQ_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM;
        std::wstring whost = widen(host);
        std::string in;
        bool first = true;
        int waited = 0;
        for (;;) {
            SecBuffer in_bufs[2]{};
            in_bufs[0] = {static_cast<unsigned long>(in.size()), SECBUFFER_TOKEN, in.empty() ? nullptr : in.data()};
            in_bufs[1] = {0, SECBUFFER_EMPTY, nullptr};
            SecBufferDesc in_desc{SECBUFFER_VERSION, 2, in_bufs};
            SecBuffer out_bufs[1]{};
            out_bufs[0] = {0, SECBUFFER_TOKEN, nullptr};
            SecBufferDesc out_desc{SECBUFFER_VERSION, 1, out_bufs};
            DWORD out_flags = 0;

            st = InitializeSecurityContextW(&cred, first ? nullptr : &ctx, whost.data(), req, 0, 0,
                                            first ? nullptr : &in_desc, 0, first ? &ctx : nullptr, &out_desc,
                                            &out_flags, nullptr);
            if (first) {
                have_ctx = true;
                first = false;
            }
            if (out_bufs[0].cbBuffer > 0 && out_bufs[0].pvBuffer != nullptr) {
                const bool sent = send_all_raw(static_cast<const char*>(out_bufs[0].pvBuffer),
                                               out_bufs[0].cbBuffer, err);
                FreeContextBuffer(out_bufs[0].pvBuffer);
                if (!sent) {
                    return false;
                }
            }
            if (st == SEC_E_OK) {
                if (in_bufs[1].BufferType == SECBUFFER_EXTRA && in_bufs[1].cbBuffer > 0) {
                    enc_in.assign(in.data() + (in.size() - in_bufs[1].cbBuffer), in_bufs[1].cbBuffer);
                }
                break;
            }
            if (st == SEC_I_CONTINUE_NEEDED || st == SEC_E_INCOMPLETE_MESSAGE) {
                if (st == SEC_I_CONTINUE_NEEDED) {
                    if (in_bufs[1].BufferType == SECBUFFER_EXTRA && in_bufs[1].cbBuffer > 0) {
                        in = in.substr(in.size() - in_bufs[1].cbBuffer);
                    } else {
                        in.clear();
                    }
                    if (!in.empty()) {
                        continue;  // process remaining handshake bytes before reading more
                    }
                }
                // Read more handshake bytes.
                for (;;) {
                    if (aborted()) {
                        err = "aborted";
                        return false;
                    }
                    const int w = wait_socket(sock, false, 250);
                    if (w < 0) {
                        err = wsa_error("select");
                        return false;
                    }
                    if (w == 0) {
                        waited += 250;
                        if (waited >= kHandshakeTimeoutMs) {
                            err = "TLS handshake timed out";
                            return false;
                        }
                        continue;
                    }
                    char buf[16384];
                    const int n = ::recv(sock, buf, sizeof(buf), 0);
                    if (n == 0) {
                        err = "server closed the connection during the TLS handshake";
                        return false;
                    }
                    if (n == SOCKET_ERROR) {
                        if (WSAGetLastError() == WSAEWOULDBLOCK) {
                            continue;
                        }
                        err = wsa_error("recv");
                        return false;
                    }
                    in.append(buf, static_cast<std::size_t>(n));
                    break;
                }
                continue;
            }
            err = hex_status("TLS handshake (InitializeSecurityContext)", st);
            return false;
        }

        st = QueryContextAttributesW(&ctx, SECPKG_ATTR_STREAM_SIZES, &sizes);
        if (st != SEC_E_OK) {
            err = hex_status("QueryContextAttributes", st);
            return false;
        }
        tls = true;
        return decrypt_pending(err);
    }

    bool http_upgrade(const std::string& host, std::uint16_t port, const std::string& path,
                      const std::function<bool()>& aborted, std::string& err) {
        unsigned char key_raw[16];
        for (auto& b : key_raw) {
            b = static_cast<unsigned char>(rng() & 0xFF);
        }
        std::ostringstream req;
        req << "GET " << (path.empty() ? "/" : path) << " HTTP/1.1\r\n"
            << "Host: " << host << ":" << port << "\r\n"
            << "Upgrade: websocket\r\n"
            << "Connection: Upgrade\r\n"
            << "Sec-WebSocket-Key: " << base64(key_raw, sizeof(key_raw)) << "\r\n"
            << "Sec-WebSocket-Version: 13\r\n"
            << "Sec-WebSocket-Extensions: permessage-deflate; client_max_window_bits\r\n"
            << "User-Agent: AstroneerArchipelago/" AP_ASTRONEER_VERSION "\r\n"
            << "\r\n";
        const std::string r = req.str();
        if (!send_bytes(r.data(), r.size(), err)) {
            return false;
        }
        int waited = 0;
        for (;;) {
            const auto end = plain_in.find("\r\n\r\n");
            if (end != std::string::npos) {
                const std::string head = plain_in.substr(0, end);
                plain_in.erase(0, end + 4);  // anything after the headers is already frame data
                const auto line_end = head.find("\r\n");
                const std::string status = head.substr(0, line_end);
                if (status.find(" 101") == std::string::npos) {
                    err = "WebSocket upgrade refused: " + status;
                    return false;
                }
                std::string lower = head;
                std::transform(lower.begin(), lower.end(), lower.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                const auto ext = lower.find("\r\nsec-websocket-extensions:");
                if (ext != std::string::npos) {
                    const auto ext_end = lower.find("\r\n", ext + 2);
                    const std::string value = lower.substr(ext, ext_end == std::string::npos ? std::string::npos : ext_end - ext);
                    if (value.find("permessage-deflate") != std::string::npos) {
                        deflate = start_inflater(err);
                        if (!deflate) {
                            return false;
                        }
                        server_no_takeover = value.find("server_no_context_takeover") != std::string::npos;
                    }
                }
                return true;
            }
            if (aborted()) {
                err = "aborted";
                return false;
            }
            const int rr = read_some(250, err);
            if (rr == 0) {
                waited += 250;
                if (waited >= kHandshakeTimeoutMs) {
                    err = "WebSocket upgrade timed out";
                    return false;
                }
            } else if (rr < 0) {
                if (rr == -1) {
                    err = "server closed the connection during the WebSocket upgrade";
                }
                return false;
            }
        }
    }

    // ---- permessage-deflate ----

    bool start_inflater(std::string& err) {
        stop_inflater();
        std::memset(&inflater, 0, sizeof(inflater));
        // Negative window bits: raw deflate data, no zlib header. 15 = the largest window a server may use.
        if (mz_inflateInit2(&inflater, -MZ_DEFAULT_WINDOW_BITS) != MZ_OK) {
            err = "could not initialise inflate";
            return false;
        }
        inflater_ready = true;
        return true;
    }

    void stop_inflater() {
        if (inflater_ready) {
            mz_inflateEnd(&inflater);
            inflater_ready = false;
        }
    }

    // A compressed message is the deflate stream of its payload with the trailing 00 00 FF FF removed.
    bool inflate_message(std::string& message, std::string& err) {
        if (!inflater_ready) {
            err = "compressed message without permessage-deflate";
            return false;
        }
        message.append("\x00\x00\xff\xff", 4);
        std::string out;
        unsigned char chunk[16384];
        inflater.next_in = reinterpret_cast<const unsigned char*>(message.data());
        inflater.avail_in = static_cast<unsigned int>(message.size());
        for (;;) {
            inflater.next_out = chunk;
            inflater.avail_out = sizeof(chunk);
            const int r = mz_inflate(&inflater, MZ_SYNC_FLUSH);
            out.append(reinterpret_cast<const char*>(chunk), sizeof(chunk) - inflater.avail_out);
            if (out.size() > kMaxMessageBytes) {
                err = "message too large";
                return false;
            }
            if (r == MZ_STREAM_END) {
                // The server ended its stream: the next message starts a new one.
                if (!start_inflater(err)) {
                    return false;
                }
                break;
            }
            if (r == MZ_BUF_ERROR || (r == MZ_OK && inflater.avail_in == 0 && inflater.avail_out != 0)) {
                break;  // all input consumed
            }
            if (r != MZ_OK) {
                err = "inflate failed (" + std::to_string(r) + ")";
                return false;
            }
        }
        if (server_no_takeover && !start_inflater(err)) {
            return false;
        }
        message.swap(out);
        return true;
    }

    // ---- WebSocket framing ----

    bool send_frame(std::uint8_t opcode, const char* data, std::size_t len, std::string& err) {
        std::string frame;
        frame.reserve(len + 14);
        frame.push_back(static_cast<char>(0x80 | opcode));
        if (len < 126) {
            frame.push_back(static_cast<char>(0x80 | len));
        } else if (len <= 0xFFFF) {
            frame.push_back(static_cast<char>(0x80 | 126));
            frame.push_back(static_cast<char>((len >> 8) & 0xFF));
            frame.push_back(static_cast<char>(len & 0xFF));
        } else {
            frame.push_back(static_cast<char>(0x80 | 127));
            for (int i = 7; i >= 0; --i) {
                frame.push_back(static_cast<char>((static_cast<std::uint64_t>(len) >> (8 * i)) & 0xFF));
            }
        }
        unsigned char mask[4];
        for (auto& m : mask) {
            m = static_cast<unsigned char>(rng() & 0xFF);
        }
        frame.append(reinterpret_cast<const char*>(mask), 4);
        const std::size_t base = frame.size();
        frame.append(data, len);
        for (std::size_t i = 0; i < len; ++i) {
            frame[base + i] = static_cast<char>(frame[base + i] ^ mask[i & 3]);
        }
        return send_bytes(frame.data(), frame.size(), err);
    }

    // Parses one frame from plain_in. Returns false if incomplete.
    bool take_frame(std::uint8_t& opcode, bool& fin, bool& rsv1, std::string& payload, std::string& err, bool& bad) {
        bad = false;
        if (plain_in.size() < 2) {
            return false;
        }
        const auto b0 = static_cast<unsigned char>(plain_in[0]);
        const auto b1 = static_cast<unsigned char>(plain_in[1]);
        rsv1 = (b0 & 0x40) != 0;
        if ((b0 & (deflate ? 0x30 : 0x70)) != 0) {
            err = "server sent a frame with reserved bits set (unsupported extension)";
            bad = true;
            return false;
        }
        fin = (b0 & 0x80) != 0;
        opcode = b0 & 0x0F;
        const bool masked = (b1 & 0x80) != 0;
        std::uint64_t len = b1 & 0x7F;
        std::size_t pos = 2;
        if (len == 126) {
            if (plain_in.size() < 4) {
                return false;
            }
            len = (static_cast<std::uint64_t>(static_cast<unsigned char>(plain_in[2])) << 8) |
                  static_cast<unsigned char>(plain_in[3]);
            pos = 4;
        } else if (len == 127) {
            if (plain_in.size() < 10) {
                return false;
            }
            len = 0;
            for (int i = 0; i < 8; ++i) {
                len = (len << 8) | static_cast<unsigned char>(plain_in[2 + i]);
            }
            pos = 10;
        }
        if (len > kMaxMessageBytes) {
            err = "server frame too large";
            bad = true;
            return false;
        }
        unsigned char mask[4] = {0, 0, 0, 0};
        if (masked) {
            if (plain_in.size() < pos + 4) {
                return false;
            }
            std::memcpy(mask, plain_in.data() + pos, 4);
            pos += 4;
        }
        if (plain_in.size() < pos + len) {
            return false;
        }
        payload.assign(plain_in.data() + pos, static_cast<std::size_t>(len));
        if (masked) {
            for (std::size_t i = 0; i < payload.size(); ++i) {
                payload[i] = static_cast<char>(payload[i] ^ mask[i & 3]);
            }
        }
        plain_in.erase(0, pos + static_cast<std::size_t>(len));
        return true;
    }

    void close_socket() {
        if (have_ctx) {
            DeleteSecurityContext(&ctx);
            have_ctx = false;
        }
        if (have_cred) {
            FreeCredentialsHandle(&cred);
            have_cred = false;
        }
        if (sock != INVALID_SOCKET) {
            shutdown(sock, SD_BOTH);
            closesocket(sock);
            sock = INVALID_SOCKET;
        }
        open = false;
        tls = false;
        deflate = false;
        server_no_takeover = false;
        stop_inflater();
    }
};

WsConnection::WsConnection() : impl_(new Impl()) {
    WSADATA wsa{};
    impl_->wsa_started = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
}

WsConnection::~WsConnection() {
    impl_->close_socket();
    if (impl_->wsa_started) {
        WSACleanup();
    }
    delete impl_;
}

bool WsConnection::open(const std::string& host,
                        std::uint16_t port,
                        const std::string& path,
                        bool use_tls,
                        const std::function<bool()>& aborted,
                        std::string& error) {
    Impl& I = *impl_;
    if (!I.wsa_started) {
        error = "WSAStartup failed";
        return false;
    }
    if (!I.tcp_connect(host, port, aborted, error)) {
        return false;
    }
    if (use_tls && !I.tls_handshake(host, aborted, error)) {
        I.close_socket();
        return false;
    }
    if (!I.http_upgrade(host, port, path, aborted, error)) {
        I.close_socket();
        return false;
    }
    I.open = true;
    return true;
}

bool WsConnection::compressed() const {
    return impl_->deflate;
}

void WsConnection::queue_text(std::string utf8) {
    std::lock_guard<std::mutex> lock(impl_->out_mutex);
    impl_->out_queue.push_back(std::move(utf8));
}

WsConnection::PollResult WsConnection::poll(std::string& out_message, int timeout_ms, std::string& error) {
    Impl& I = *impl_;
    if (!I.open) {
        error = "not connected";
        return PollResult::Error;
    }
    // 1. Flush outgoing messages (queued from any thread).
    std::deque<std::string> outgoing;
    {
        std::lock_guard<std::mutex> lock(I.out_mutex);
        outgoing.swap(I.out_queue);
    }
    for (const auto& msg : outgoing) {
        if (!I.send_frame(0x1, msg.data(), msg.size(), error)) {
            return PollResult::Error;
        }
    }

    // 2. Deliver one complete message, reading as needed (bounded by timeout_ms).
    bool waited_once = false;
    for (;;) {
        std::uint8_t opcode = 0;
        bool fin = false;
        bool rsv1 = false;
        bool bad = false;
        std::string payload;
        while (I.take_frame(opcode, fin, rsv1, payload, error, bad)) {
            switch (opcode) {
                case 0x9:  // ping -> pong with the same payload (RFC 6455 5.5.3)
                    if (!I.send_frame(0xA, payload.data(), payload.size(), error)) {
                        return PollResult::Error;
                    }
                    break;
                case 0xA:  // pong
                    break;
                case 0x8:  // close: echo it and finish
                    I.send_frame(0x8, payload.data(), std::min<std::size_t>(payload.size(), 2), error);
                    I.close_socket();
                    error = "Server closed WebSocket connection";
                    return PollResult::Closed;
                case 0x1:  // text
                case 0x2:  // binary (unused by Archipelago; still inflated to keep the deflate context in step)
                    if (fin) {
                        if (rsv1 && !I.inflate_message(payload, error)) {
                            return PollResult::Error;
                        }
                        if (opcode == 0x1) {
                            out_message = std::move(payload);
                            return PollResult::Message;
                        }
                    } else {
                        I.fragment = std::move(payload);
                        I.fragment_active = true;
                        I.fragment_compressed = rsv1;  // RSV1 is only set on a message's first frame
                        I.fragment_is_text = (opcode == 0x1);
                    }
                    break;
                case 0x0:  // continuation
                    if (I.fragment_active) {
                        I.fragment += payload;
                        if (I.fragment.size() > kMaxMessageBytes) {
                            error = "message too large";
                            return PollResult::Error;
                        }
                        if (fin) {
                            I.fragment_active = false;
                            std::string message = std::move(I.fragment);
                            I.fragment.clear();
                            if (I.fragment_compressed && !I.inflate_message(message, error)) {
                                return PollResult::Error;
                            }
                            if (I.fragment_is_text) {
                                out_message = std::move(message);
                                return PollResult::Message;
                            }
                        }
                    }
                    break;
                default:
                    error = "unknown WebSocket opcode " + std::to_string(opcode);
                    return PollResult::Error;
            }
        }
        if (bad) {
            return PollResult::Error;
        }
        if (waited_once) {
            return PollResult::Idle;
        }
        waited_once = true;
        const int r = I.read_some(timeout_ms, error);
        if (r == 0) {
            return PollResult::Idle;
        }
        if (r == -1) {
            I.close_socket();
            error = "Server closed the connection";
            return PollResult::Closed;
        }
        if (r < 0) {
            return PollResult::Error;
        }
        waited_once = false;  // got bytes: parse them, then allow one more bounded wait
        timeout_ms = 0;
    }
}

void WsConnection::close() {
    Impl& I = *impl_;
    if (I.open) {
        std::string ignored;
        const char code[2] = {static_cast<char>(0x03), static_cast<char>(0xE8)};  // 1000 normal closure
        I.send_frame(0x8, code, sizeof(code), ignored);
    }
    I.close_socket();
}

#else  // !_WIN32: the mod only ships for Windows; keep the module compiling elsewhere.

struct WsConnection::Impl {};
WsConnection::WsConnection() : impl_(new Impl()) {}
WsConnection::~WsConnection() { delete impl_; }
bool WsConnection::open(const std::string&, std::uint16_t, const std::string&, bool, const std::function<bool()>&,
                        std::string& error) {
    error = "WebSockets require Windows";
    return false;
}
void WsConnection::queue_text(std::string) {}
WsConnection::PollResult WsConnection::poll(std::string&, int, std::string& error) {
    error = "WebSockets require Windows";
    return PollResult::Error;
}
void WsConnection::close() {}
bool WsConnection::compressed() const { return false; }

#endif

} // namespace ap_astroneer
