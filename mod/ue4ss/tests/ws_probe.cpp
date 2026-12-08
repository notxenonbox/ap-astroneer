// Manual check of the WebSocket transport against a live Archipelago server (run under Wine/Windows):
//   ws_probe.exe <host> <port> [tls]
// Prints every message's size and start; requests the DataPackage, which servers send compressed when
// permessage-deflate is negotiated.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "ws_transport.hpp"

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: ws_probe <host> <port> [tls]\n");
        return 2;
    }
    ap_astroneer::WsConnection ws;
    std::string err;
    if (!ws.open(argv[1], static_cast<std::uint16_t>(std::atoi(argv[2])), "/", argc > 3, [] { return false; }, err)) {
        std::printf("open failed: %s\n", err.c_str());
        return 1;
    }
    std::printf("connected (permessage-deflate: %s)\n", ws.compressed() ? "on" : "off");
    bool asked = false;
    int messages = 0;
    for (int i = 0; i < 100 && messages < 4; ++i) {
        std::string msg;
        const auto r = ws.poll(msg, 200, err);
        if (r == ap_astroneer::WsConnection::PollResult::Message) {
            ++messages;
            std::printf("message %d: %zu bytes: %.100s\n", messages, msg.size(), msg.c_str());
            if (std::getenv("WS_PROBE_DUMP") != nullptr) {
                std::printf("BEGIN\n%s\nEND\n", msg.c_str());
            }
            if (!asked) {
                asked = true;
                for (int n = 0; n < 3; ++n) {  // repeated: later messages reuse the server's deflate context
                    ws.queue_text(R"([{"cmd":"GetDataPackage","games":["Astroneer"]}])");
                }
            }
        } else if (r != ap_astroneer::WsConnection::PollResult::Idle) {
            std::printf("poll failed: %s\n", err.c_str());
            return 1;
        }
    }
    ws.close();
    return messages == 4 ? 0 : 1;
}
