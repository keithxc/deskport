# DeskPort MCP Server (`deskport mcp`)

`deskport mcp` embeds a native stdio [Model Context Protocol (MCP)](https://modelcontextprotocol.io/) server directly inside the `deskport` binary across **macOS, Linux, and Windows (x86_64 and ARM64)**.

AI agents (Antigravity, Claude Code, Codex, Cursor, etc.) can headlessly inspect and operate paired **remote DeskPort hosts, VMs, and VPS instances**—without opening a local GUI window, stealing local focus, or enabling VNC.

## Security & Trust Model

- **Remote-only policy boundary**: Local/loopback targets (`local`, `self`, `localhost`, `127.0.0.1`, `::1`) are explicitly rejected. The backend router keeps a clean extension slot without enabling local machine control.
- **Reuses DeskPort's existing trust boundary**: `deskport mcp` connects only to remote hosts you have already paired (`peers.json` mTLS pin) or explicitly authorized via a single-use 5-minute `dpk1` key.
- **No extra listening ports by default**: Communicates strictly over stdio (JSON-RPC 2.0, both newline-delimited MCP framing and `Content-Length:` framing).
- **Opt-in loopback-only Web preview**: `deskport_preview` / `--preview` is off by default; when enabled it binds strictly to `127.0.0.1` with a 256-bit random token and is strictly **read-only**.
- **Zero credential leakage**: `deskport_list_hosts` exposes only saved names, host IDs, OS, addresses, and ports—never private keys, certificates, or session tokens.
- **Clean input release**: `deskport_disconnect` and EOF/shutdown always release held keys, modifier keys, mouse buttons, touch contacts, and stylus state before tearing down the session.

## Low-Load VM/VPS Streaming & Clean Keyframe Capture

- **Default `on_demand` mode**: On compatible hosts (macOS and Linux hosts advertising `videoPause: 1`), `deskport mcp` pauses the host video encoder immediately after receiving the initial clean IDR keyframe. Between screenshots, host encoding CPU/GPU load and video UDP traffic drop to near zero while display lease, input, and clipboard stay live.
- **Zero broken P-frames**: `deskport_screenshot` wakes the host encoder on demand, rejects any corrupt or non-IDR P-frame until a clean decoded IDR keyframe arrives, and re-pauses the host encoder before local PNG/JPEG encoding. Hosts without `videoPause` gracefully fall back to low-bitrate Data Saver streaming.
- **Anti-sleep & safe black-screen wake**:
  - Enabled by default (`keep_awake: true`, every `45s`), sending a harmless net-zero relative pointer pulse (`+1,0` then `-1,0`) so idle VMs/hosts do not blank their display without triggering keys, Sticky Keys, or focus shifts.
  - If a display is already black (`wake_if_black: true`), performs a two-stage harmless wake (pointer nudge + center move, then bare `LCtrl` tap) and captures a fresh clean IDR keyframe rather than injecting `Tab`.
- **Live Web viewer auto-coupling**: Opening the optional read-only `127.0.0.1` preview URL automatically promotes the session to `continuous` live video; closing the browser tab automatically returns to `on_demand` sleep after a short debounce.

## Quick Setup

### MCP client configuration

macOS:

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

Linux / Windows (when `deskport` is on `PATH`):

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

### Startup flags

- `--host TARGET`: Pre-connect to a saved remote host/VM at startup.
- `--width N` / `--height N`: Fixed virtual display size (`640..3840` × `360..2160`, default `1280x800`).
- `--scale 1|2`: Remote display backing scale factor (default `1`).
- `--display-policy POLICY`: `primary_only` (default, ideal for VMs), `primary_mirror`, or `extend`.
- `--stream-mode MODE`: `on_demand` (default) or `continuous`.
- `--fps N`: Max decode FPS (`5..30`, default `8`) during continuous video.
- `--data-saver` / `--no-data-saver`: Toggle low-bandwidth Data Saver mode (default on).
- `--keep-awake-interval SEC` / `--no-keep-awake`: Configure or disable periodic anti-sleep pulses (default `45s`).
- `--takeover`: Replace an active DeskPort session when pre-connecting.
- `--preview` / `--preview-port PORT`: Start the local `127.0.0.1` read-only Web live screen viewer at startup (URL printed to `stderr`).
- `--log-stderr`: Forward Qt diagnostic logs to `stderr` (`stdout` remains strictly JSON-RPC).

## Available Tools (20)

| Tool | Description |
| --- | --- |
| `deskport_list_hosts` | List paired remote DeskPort hosts/VMs/VPS (includes host `os` and capabilities; no secrets). |
| `deskport_status` | Return connection state, host OS, stream dimensions/scale, display policy, stream mode (`on_demand`/`continuous`), pause/keep-awake state, touch/pen support, corrupt-frame counters, and preview status. |
| `deskport_connect` | Connect headlessly to a remote host/VM/VPS (`target` or `dpk1` key) with fixed `width`/`height`/`scale`, `display_policy`, `stream_mode`, `fps`, `data_saver`, `keep_awake`, `allow_takeover`, `app_name`. |
| `deskport_disconnect` | Release all remote input (mouse, keyboard, touch, pen) and disconnect cleanly. |
| `deskport_resize` | Resize the remote VM/host virtual display (`width`, `height`, `scale`) mid-session without losing admission. |
| `deskport_stream_mode` | Switch between `on_demand` and `continuous`, or update `fps` and `keep_awake` settings live. |
| `deskport_preview` | Start, stop, or inspect the local `127.0.0.1` read-only Web live screen viewer (`start`/`stop`/`status`). |
| `deskport_screenshot` | Capture a clean PNG or JPEG frame (auto-resumes for clean IDR in `on_demand`, supports `region` crop, `include_image: false`, `save_path`, and safe black-screen wake). |
| `deskport_wait` | Sleep for `ms` or poll clean frames until screen pixels change (`wait_for_change: true`). |
| `deskport_click` | Move to `(x, y)` and click (`left`/`right`/`middle`/`x1`/`x2`, `count`, optional `modifiers` and `coord_width`/`coord_height`). |
| `deskport_move` | Move the pointer to `(x, y)` without clicking. |
| `deskport_drag` | Smoothly drag from `(from_x, from_y)` to `(to_x, to_y)` with optional `modifiers`. |
| `deskport_scroll` | Send vertical (`delta_y`) and/or horizontal (`delta_x`) high-resolution scroll events, optionally moving to `(x, y)` first. |
| `deskport_key` | Send a key or chord (`Return`, `Tab`, `Cmd+L`, `Ctrl+Shift+V`, `F1`–`F24`, `RShift`, `Numpad0`–`9`, `VolumeUp`, etc.) with `action: tap \| down \| up`. |
| `deskport_type_text` | Type UTF-8 text with `method: auto \| utf8 \| paste` (`auto` uses OS-aware encrypted clipboard paste with backup/restore for non-ASCII or long text). |
| `deskport_touch` | Native multi-touch simulation (`tap`, `long_press`, `swipe` 1–5 fingers, `pinch`, and raw `down`/`move`/`up`/`hover`/`cancel`/`cancel_all`) across macOS, Linux, and Windows hosts. |
| `deskport_pen` | Native stylus/tablet pen simulation (`tap`, pressure/tilt/rotation `stroke`, `pen`/`eraser`, barrel buttons, and raw phases) across macOS, Linux, and Windows hosts. |
| `deskport_batch` | Execute up to 32 DeskPort actions in a single MCP round-trip with optional trailing `screenshot_after`. |
| `deskport_clipboard_get` | Read UTF-8 text from the remote clipboard over DeskPort's encrypted clipboard channel. |
| `deskport_clipboard_set` | Write UTF-8 text to the remote clipboard. |

## Coordinate Space

`deskport_screenshot` returns the remote stream dimensions (`stream_width` × `stream_height`) and encoded image dimensions (`image_width` × `image_height`).

- For mouse tools (`deskport_click`, `deskport_move`, `deskport_drag`, `deskport_scroll`), pass stream pixels or set `coord_width`/`coord_height` to match `image_width`/`image_height`.
- For `deskport_touch` and `deskport_pen`, pass pixels (with optional `coord_width`/`coord_height`), or pass normalized `[0.0, 1.0]` coordinates with `coord_width: 1` and `coord_height: 1`.
