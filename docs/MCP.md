# DeskPort MCP Server (`deskport mcp`)

`deskport mcp` embeds a native stdio [Model Context Protocol (MCP)](https://modelcontextprotocol.io/) server directly inside the `deskport` binary on macOS, Linux, and Windows.

AI agents (Antigravity, Claude Code, Codex, Cursor, etc.) can headlessly inspect and operate any paired DeskPort host—physical machines or headless virtual machines—without opening a local GUI window, stealing host focus, or enabling VNC.

## Security & Trust Model

- **Reuses DeskPort's existing trust boundary**: `deskport mcp` connects only to hosts you have already paired (`peers.json` mTLS pin) or explicitly authorized via a single-use 5-minute `dpk1` key.
- **No extra listening ports**: Communicates strictly over stdio (JSON-RPC 2.0, both newline-delimited MCP framing and `Content-Length:` framing).
- **Zero credential leakage**: `deskport_list_hosts` exposes only saved names, host IDs, addresses, and ports—never private keys, certificates, or session tokens.
- **Clean input release**: `deskport_disconnect` and EOF/shutdown always release held modifier keys and mouse buttons before tearing down the session.
- **Silent & low-bandwidth by default**: Audio playback is disabled and Data Saver mode (`8 fps`, low bitrate) is enabled by default.

## Quick Setup

### MCP client configuration

Add DeskPort to your MCP client configuration:

```json
{
  "mcpServers": {
    "deskport": {
      "command": "/Applications/DeskPort.app/Contents/MacOS/DeskPort",
      "args": ["mcp"]
    }
  }
}
```

On Linux or Windows (when `deskport` is on `PATH`):

```json
{
  "mcpServers": {
    "deskport": {
      "command": "deskport",
      "args": ["mcp"]
    }
  }
}
```

Optional startup flags:

- `--host TARGET`: Pre-connect to a saved host name, UUID, or address at startup.
- `--width N` / `--height N`: Requested virtual display size when using `--host` (default `1280x800`).
- `--fps N`: Decode cap between `5` and `30` (default `8`).
- `--data-saver` / `--no-data-saver`: Toggle low-bandwidth Data Saver mode (default on).
- `--takeover`: Replace an active DeskPort session when pre-connecting.
- `--log-stderr`: Forward Qt diagnostic logs to `stderr` (`stdout` remains strictly JSON-RPC).

## Available Tools

| Tool | Description |
| --- | --- |
| `deskport_list_hosts` | List paired DeskPort hosts saved on this machine (no secrets). |
| `deskport_status` | Return current connection state, stream dimensions, decoded frame count, and clipboard readiness. |
| `deskport_connect` | Connect headlessly to a saved host (`target`) or `dpk1` key with optional `width`, `height`, `fps`, `data_saver`, `allow_takeover`, `app_name`. |
| `deskport_disconnect` | Release held input and disconnect cleanly. |
| `deskport_screenshot` | Capture the latest decoded screen frame as a base64 PNG or JPEG MCP image plus metadata (`stream_width`, `stream_height`, `image_width`, `image_height`, `woke_display`, `is_black`). Automatically sends a harmless `Tab` key and re-captures when a sleeping black display is detected (`wake_if_black: true`). |
| `deskport_click` | Move to `(x, y)` and click (`left`/`right`/`middle`, `count`, optional `modifiers` and `coord_width`/`coord_height`). |
| `deskport_move` | Move the pointer to `(x, y)` without clicking. |
| `deskport_drag` | Press and smoothly drag from `(from_x, from_y)` to `(to_x, to_y)`. |
| `deskport_scroll` | Send vertical (`delta_y`) and/or horizontal (`delta_x`) high-resolution scroll events, optionally moving to `(x, y)` first. |
| `deskport_key` | Send a single key or modifier chord (`Return`, `Tab`, `Escape`, `Cmd+L`, `Ctrl+C`, `Cmd+Shift+V`, `F1`–`F24`). |
| `deskport_type_text` | Type UTF-8 text (maps newlines to `Return` and tabs to `Tab`; optional `submit: true`). |
| `deskport_clipboard_get` | Read UTF-8 text from the remote clipboard over DeskPort's encrypted clipboard channel. |
| `deskport_clipboard_set` | Write UTF-8 text to the remote clipboard (recommended before `Cmd+V` / `Ctrl+V` for CJK or multi-paragraph text). |

## Coordinate Space

`deskport_screenshot` returns both the remote stream size (`stream_width` × `stream_height`) and the encoded image size (`image_width` × `image_height`, scaled down when `max_width` is smaller than `stream_width`).

When calling `deskport_click`, `deskport_move`, `deskport_drag`, or `deskport_scroll`, either pass coordinates in stream pixels or pass `coord_width: image_width` and `coord_height: image_height` so DeskPort maps them automatically.
