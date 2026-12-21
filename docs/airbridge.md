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
- 4.78.0: `:airbridge pwa|push status/test|mdns on|off|cert|dragapps allow|deny|list|service install|uninstall|start|stop|status` — installable PWA + Web Push, mDNS `airbridge.local`, SAN cert download/instructions, drag source allow/deny lists, optional Windows service host (explicit opt-in, never auto-installed). Chrome MV3 extension in `extension/` (load-unpacked; not on the Web Store).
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
| Find-my-phone vibration | Partial | 4.78.0: WebSocket push + service-worker notification/vibrate, else Web Push; still needs the PWA/tab alive or a push subscription, and iOS has no vibrate (push only as installed Home-Screen app, iOS 16.4+) |
| Web Push | Partial | 4.78.0: VAPID (ES256) + RFC 8291/8188 aes128gcm payload encryption, subscription endpoints, 404/410 pruning; needs secure context + browser push service (FCM/Mozilla/Apple); live delivery unverified |
| Dynamic Island hub | Done | 4.77.0: accent picker/swatches, light/dark theme, confetti toggle, Ctrl+K command palette in web UI, room rename wired in, flyout uses hub theme/accent. Host changes persist room-wide; guests apply locally |
| Drag-start flyout | Partial | 4.78.0 drag-v2: WH_MOUSE_LL + registered drag-image classes, layered drag-image-like window at cursor, OLE cursor-shape transition, file-surface vs generic-container thresholds, per-app allow/deny lists (`:airbridge dragapps`); hot-edge hold fallback; toggleable. 4.81.0: evidence tracker latches drag-image/OLE-feedback across a drag's evals, counts only no-drop/app-defined cursor shapes as feedback, vetoes on caption/deny evidence (decision table unchanged, synthetic-sequence tested). Still heuristic — no UIA drag events (Explorer file surfaces do not raise them); non-allowlisted apps without drag evidence will not trigger |
| WebSocket realtime | Done | 4.77.0: RFC 6455 server (own SHA-1/base64, fragmentation, ping/pong), push chat/clip/presence/progress/transfer/findphone, polling fallback with reconnect backoff |
| Native mobile/desktop apps | Partial | 4.78.0: installable PWA (manifest + service worker + offline shell + install prompt) and MV3 Chrome extension; no native iOS/Android/desktop apps; host is Windows-only. PWA install/push need a secure context (HTTPS :8976 with cert accepted, or localhost) — plain-HTTP LAN cannot register a service worker |
| Always-on background service | Partial | 4.78.0 opt-in only: `:airbridge autostart on` (with StarDesktop), HKCU Run entry, or real Windows service `StarDesktopAirBridge` via `:airbridge service install [auto|manual]` (admin, explicit, never auto-installed; settings snapshot to HKLM at install; 4.81.0 `:airbridge service refresh` re-snapshots and the running service applies live within ~5 s — reinstall/restart only for exe path, account/start-type, new binary, or HTTPS cert after LAN-IP change). Default remains OFF every start by design |
| Chrome extension | Partial | 4.78.0: MV3 extension in `extension/` (context menus page/link/selection/image, popup send-tab/clipboard/file, pairing via room URL+PIN to bearer token); 4.81.0 pairing tokens persist across room/process restart (hash-only storage, revocable via `:airbridge exttokens` / host API, 30-day default expiry `AbExtTokenDays`; pre-4.81 pairings need one re-pair); load-unpacked only, not published on the Web Store |
| HTTPS | Partial | 4.78.0 opt-in (`:airbridge https on`, default off): Schannel TLS on :8976 with self-signed cert **with SANs** (LAN IP, hostname, `airbridge.local`, localhost), `/cert.cer` download + `/cert` install instructions, fingerprint QR/status. Browsers still warn until the cert is trusted on the device. Optional mDNS responder (`:airbridge mdns on`, default off) advertises `airbridge.local`; may contend with Windows DNS Client on UDP 5353. Runtime-unverified on real Windows |
| macOS/Linux host | Not done | StarDesktop is a Windows shell |
