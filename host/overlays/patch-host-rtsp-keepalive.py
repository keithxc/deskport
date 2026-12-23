#!/usr/bin/env python3
"""Enable optional persistent encrypted RTSP keep-alive and pipelining on Sunshine.

Legacy Moonlight clients never send X-DP-Keep-Alive: 1 and keep the original
one-request-per-TCP-connection behavior unchanged. DeskPort clients detect
DeskPortRtspKeepAlive=1 in /launch or /resume XML responses and pipeline
encrypted RTSP frames over a single TCP connection with TCP_NODELAY.
"""
from pathlib import Path
import sys

root = Path(sys.argv[1])


def patch_once(relative: str, old: str, new: str) -> None:
    p = root / relative
    s = p.read_text()
    if new in s:
        return
    count = s.count(old)
    if count != 1:
        raise SystemExit(f"Expected 1 anchor in {relative}, found {count}: {old!r}")
    p.write_text(s.replace(old, new, 1))


# Advertise persistent encrypted RTSP support on paired /launch and /resume responses.
patch_once(
    "src/nvhttp.cpp",
    '    tree.put("root.gamesession", 1);',
    '    tree.put("root.gamesession", 1);\n    tree.put("root.DeskPortRtspKeepAlive", 1);',
)
patch_once(
    "src/nvhttp.cpp",
    '    tree.put("root.resume", 1);',
    '    tree.put("root.resume", 1);\n    tree.put("root.DeskPortRtspKeepAlive", 1);',
)

# Disable Nagle's algorithm on accepted RTSP sockets so persistent replies flush immediately.
patch_once(
    "src/rtsp.cpp",
    """        socket->session = launch_session;
        socket->read();""",
    """        boost::system::error_code nodelay_ec;
        socket->sock.set_option(tcp::no_delay(true), nodelay_ec);
        socket->session = launch_session;
        socket->read();""",
)

# Treat clean peer EOF between keep-alive messages as a normal close.
patch_once(
    "src/rtsp.cpp",
    """      if (ec || bytes < sizeof(encrypted_rtsp_header_t)) {
        BOOST_LOG(error) << "RTSP: handle_read_encrypted_header(): Couldn't read from tcp socket: "sv << ec.message();""",
    """      if (ec == boost::asio::error::eof) {
        return;
      }

      if (ec || bytes < sizeof(encrypted_rtsp_header_t)) {
        BOOST_LOG(error) << "RTSP: handle_read_encrypted_header(): Couldn't read from tcp socket: "sv << ec.message();""",
)

# Keep encrypted RTSP sockets open across pipelined requests when X-DP-Keep-Alive: 1 is set
# and the command is not PLAY (the terminal handshake step).
patch_once(
    "src/rtsp.cpp",
    """      socket->handle_data(std::move(req));
    }""",
    """      const char *keep_alive = getOptionContent(req->options, "X-DP-Keep-Alive");
      const bool keep_open = keep_alive != nullptr && std::string_view(keep_alive) == "1"sv &&
        req->message.request.command != nullptr && std::string_view(req->message.request.command) != "PLAY"sv;
      socket->handle_data(std::move(req));
      if (keep_open && socket->sock.is_open()) {
        socket->begin = socket->msg_buf.data();
        socket->read();
      }
    }""",
)

patch_once(
    "src/rtsp.cpp",
    """    void handle_msg(tcp::socket &sock, launch_session_t &session, msg_t &&req) {
      auto func = _map_cmd_cb.find(req->message.request.command);
      if (func != std::end(_map_cmd_cb)) {
        func->second(this, sock, session, std::move(req));
      } else {
        cmd_not_found(sock, session, std::move(req));
      }

      boost::system::error_code ec;
      sock.shutdown(boost::asio::socket_base::shutdown_type::shutdown_both, ec);
    }""",
    """    void handle_msg(tcp::socket &sock, launch_session_t &session, msg_t &&req) {
      const char *keep_alive = getOptionContent(req->options, "X-DP-Keep-Alive");
      const bool keep_open = session.rtsp_cipher && keep_alive != nullptr &&
        std::string_view(keep_alive) == "1"sv &&
        req->message.request.command != nullptr &&
        std::string_view(req->message.request.command) != "PLAY"sv;
      auto func = _map_cmd_cb.find(req->message.request.command);
      if (func != std::end(_map_cmd_cb)) {
        func->second(this, sock, session, std::move(req));
      } else {
        cmd_not_found(sock, session, std::move(req));
      }

      if (!keep_open) {
        boost::system::error_code ec;
        sock.shutdown(boost::asio::socket_base::shutdown_type::shutdown_both, ec);
      }
    }""",
)
