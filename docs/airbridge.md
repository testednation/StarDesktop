# AirBridge-style room sharing in StarDesktop

Native, clean-room implementation inspired by the public feature list of
[ursishant/airbridge](https://github.com/ursishant/airbridge) (Apache-2.0).
No upstream TypeScript/React code is used and no Node runtime is required;
it is built on StarDrop's existing LocalSend v2 discovery/transfer, the
:8974 web-drop port, the built-in QR encoder and the stored-ZIP writer.

## Use

- `:airbridge on` — start the room server (OFF by default, every start) and
  show the QR pairing card. `:bridge` is an alias. (`:airdrop` already meant
  the StarDrop radar and still does.)
- `:airbridge off|status|qr|flyout|vault`
- 4.77.0: `:airbridge dragflyout|autostart|https|accent|theme|confetti|find|hub` — WebSocket realtime (polling fallback), drag-start flyout heuristic, hub customization + Ctrl+K palette, opt-in autostart, opt-in HTTPS :8976 (self-signed).
- `:airbridge pin 1234` / `pin off` — optional 4-digit room PIN
- `:airbridge room <name>`, `capacity <n>` (0 = unlimited, max 100)
- `:airbridge uploads|clip|chat|whitelist|pinqr on|off`
  (clipboard sync defaults OFF; PIN-in-QR defaults OFF)
- `:airbridge approve <name>`, `kick <name>` — host approval whitelist
- Devices join from any browser at `http://<host-LAN-IP>:8974/` — no install.
- Drag files to the top screen edge and hold ~0.6 s (while the server is on),
  or run `:airbridge flyout`, or click **AirBridge** in the StarDrop radar:
  a Dynamic Island-style flyout appears with discovered LocalSend peers and a
  "Drop to share with room" vault zone. Dropping on a peer sends via
  LocalSend; dropping on the vault copies into the room vault. Esc or 15 s
  idle hides it; it never takes focus and follows the cursor's monitor.
- Vault files live in `Downloads\StarDrop\Vault`. `:share <file>` while the
  room is on copies the file into the vault and shows the room QR.

## Threat model (brief)

- Server is off until explicitly enabled; settings persist, the on/off state
  does not. Only private/LAN source addresses (10/8, 172.16/12, 192.168/16,
  169.254/16, localhost) are accepted; everything else is dropped.
- Traffic is plain HTTP on the LAN by default (same as upstream AirBridge and
  LocalSend web drop): anyone who can sniff your Wi-Fi can read it. Use a PIN
  on shared networks, don't enable the room on networks you don't trust, or
  enable opt-in HTTPS (`:airbridge https on`, self-signed — verify fingerprint).
- PINs are compared in constant time; 5 wrong tries lock that IP out with
  exponential backoff (5 s → 300 s). Sessions are HMAC-SHA256-signed cookies
  (`HttpOnly; SameSite=Strict`, 12 h expiry, per-boot secret), so restarting
  StarDesktop invalidates every session.
- Optional host-approval whitelist: new devices wait until
  `:airbridge approve <name>`. Kicking a device invalidates its session
  immediately. Room capacity is enforced at join.
- Vault paths are traversal-proof: absolute paths, drive letters and `..`
  are rejected and every component is sanitized; nothing outside the vault
  is listed, downloaded or deleted. Uploads land only in the vault.
  Reveal-in-Explorer is host-localhost only. Previews are served with
  `nosniff` + sandboxed CSP.
- Clipboard sync is opt-in (default off) and text-only; when on, text copied
  on the host is visible to everyone in the room — don't copy passwords.

## Parity vs the AirBridge README

| AirBridge feature | StarDesktop | Notes |
|---|---|---|
| Zero-install browser clients | Done | Phone/tablet/desktop browser, QR pairing |
| Recursive folder upload | Done | `webkitdirectory` + drag-drop folder walk, hierarchy preserved |
| Large-file streaming / resumable | Done | 4 MB chunks, offset-checked resume (`/api/upload-size`), progress bar |
| Vault grid/list + previews | Done | Image/video/audio/PDF/text preview, range requests for media |
| Bulk download ZIP / bulk delete | Done | On-demand stored ZIP streamed, delete to Recycle Bin |
| Reveal in Explorer | Done | Host-localhost only |
| Room name / capacity / kick | Done | `:airbridge` commands, enforced server-side |
| Upload/clipboard/chat toggles | Done | Enforced server-side, persisted |
| 4-digit PIN + HMAC sessions | Done | Constant-time compare, exponential lockout |
| Host approval whitelist | Done | Approve/kick by device name |
| Targeted peer sharing quota/expiry | Done | `/api/share` token bound to a device, quota + expiry |
| Live clipboard sync | Done | 4.77.0: WebSocket push (polling fallback), echo-suppressed, opt-in default off |
| Peer chat + presence + ping/ring | Done | 4.77.0: WebSocket push with polling fallback; ping beeps + vibrates the target browser |
| Host battery telemetry | Done | Shown in web UI header |
| Host ping chime | Done | Beep + toast on the host |
| Find-my-phone vibration | Partial | 4.77.0: instant WebSocket push (`:airbridge find <name>`), but only while that phone's browser tab is open (`navigator.vibrate`); iOS Safari does not support it |
| Dynamic Island hub | Done | 4.77.0: accent picker/swatches, light/dark theme, confetti toggle, Ctrl+K command palette in web UI, room rename wired in, flyout uses hub theme/accent. Host changes persist room-wide; guests apply locally |
| Drag-start flyout | Partial | 4.77.0: WH_MOUSE_LL heuristic (held ≥200 ms, moved ≥24 px, shell drag-image window or allowlisted file surface + no-drop cursor, etc.) shows flyout on drag start; hot-edge hold remains fallback; `:airbridge dragflyout off` disables. Non-allowlisted apps without drag image won't trigger; long Explorer drags can false-positive |
| WebSocket realtime | Done | 4.77.0: RFC 6455 server (own SHA-1/base64, fragmentation, ping/pong), push chat/clip/presence/progress/transfer/findphone, polling fallback with reconnect backoff |
| Native mobile/desktop apps | Not done | Browser clients only; host is Windows-only (StarDesktop itself) |
| Always-on background service | Partial | 4.77.0 opt-in only: `:airbridge autostart on` starts server with StarDesktop; `:airbridge autostart windows` adds HKCU Run entry. Default remains OFF every start by design; no Windows service/daemon |
| Chrome extension | Not done | — |
| HTTPS | Partial | 4.77.0 opt-in (`:airbridge https on`, default off): Schannel TLS 1.2/1.3 on :8976 with self-signed cert (no SAN — browsers warn; verify SHA-1 fingerprint from `:airbridge status`/`https qr`). HTTP mode unchanged. Runtime-unverified on real Windows |
| macOS/Linux host | Not done | StarDesktop is a Windows shell |
