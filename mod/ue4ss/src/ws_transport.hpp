#pragma once

// Minimal WebSocket client (RFC 6455) on raw Winsock, with TLS via Windows SChannel.
//
// Why not WinHTTP: Wine/Proton 9's WinHttpWebSocketReceive answers a server PING with a PONG but
// never consumes the ping's payload, so the next read parses payload bytes as a frame header and
// fails with ERROR_WINHTTP_INVALID_SERVER_RESPONSE (12152). Archipelago servers ping every 20 s with
// a 4-byte payload, which dropped the connection every 20 s under Proton.
//
// Compression: offers permessage-deflate (RFC 7692) and inflates compressed server messages with miniz
// (third_party/miniz), keeping the inflate context between messages unless the server turns that off.
// Outgoing messages are sent uncompressed, which the RFC allows. Archipelago servers warn clients that
// do not support compression.
//
// Threading: open(), poll() and close() must all be called from one thread (the network worker).
// queue_text() is thread-safe; queued messages are sent by the next poll(). The socket and the TLS
// context are therefore only ever touched by a single thread.

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>

namespace ap_astroneer {

class WsConnection {
public:
    WsConnection();
    ~WsConnection();

    WsConnection(const WsConnection&) = delete;
    WsConnection& operator=(const WsConnection&) = delete;

    // TCP connect + optional TLS handshake + HTTP upgrade. Blocking, but polls `aborted` regularly.
    bool open(const std::string& host,
              std::uint16_t port,
              const std::string& path,
              bool use_tls,
              const std::function<bool()>& aborted,
              std::string& error);

    void queue_text(std::string utf8);

    enum class PollResult { Message, Idle, Closed, Error };
    // Sends queued messages, then waits up to timeout_ms for one complete text message.
    PollResult poll(std::string& out_message, int timeout_ms, std::string& error);

    // Sends a close frame (best effort) and closes the socket.
    void close();

    // True when the server accepted permessage-deflate (RFC 7692) in the upgrade.
    bool compressed() const;

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

} // namespace ap_astroneer
