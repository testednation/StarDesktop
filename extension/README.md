# StarDesktop AirBridge — Chrome extension (MV3)

Send pages, links, selections, images, clipboard text and files from Chrome
(or any Chromium browser: Edge, Brave, Arc…) to your StarDesktop AirBridge
room on the LAN. No remote code, no accounts, no cloud: the extension talks
only to the room address you pair with.

## Load unpacked

1. On the host PC: `:airbridge on` and `:airbridge pin 1234` (pick your PIN).
   Note the room address from `:airbridge status`, e.g. `http://192.168.1.50:8974/`
   (or `http://airbridge.local:8974/` with `:airbridge mdns on`).
2. In Chrome open `chrome://extensions`, enable **Developer mode** (top right).
3. **Load unpacked** → select this `extension/` folder.
4. Click the extension icon → **Pairing / options**, enter the room address
   and PIN, **Pair**. Chrome asks for permission to access that one origin —
   allow it. If the room uses host-approval whitelist, approve the device on
   the host (`:airbridge approve <name>`).

## Use

- Right-click a page / link / selection / image → **Send … to AirBridge room**.
  Pages, links and images land as a chat message plus a `.url` shortcut in
  the vault; selections as chat text plus a `.txt` in the vault. (Image sends
  the image URL, not the binary — use the popup upload for files.)
- Toolbar popup: **Send current tab**, **Send clipboard text**, or upload
  file(s) to the vault (chunked, resumable like the web UI).

## Pairing / security notes

- Pairing (`POST /api/ext-pair`) exchanges the room PIN — with the same
  lockout as web joins — for a 30-day bearer token stored in
  `chrome.storage.local`. The server is LAN-only; since StarDesktop
  4.81.0 pairing tokens survive room/process restarts (stored hash-only
  server-side, revocable with `:airbridge exttokens`), so re-pairing is
  only needed after expiry (30 days by default), revocation, or when
  upgrading a pre-4.81 pairing.
- Permissions: `contextMenus`, `storage`, `activeTab`, `clipboardRead`
  (popup clipboard button), and *optional* host permission requested for
  exactly the paired room origin at pair time.
- HTTPS rooms (`https://…:8976`, `:airbridge https on`) work too; accept or
  install the self-signed certificate first (room `/cert` page explains how).

## Files

`manifest.json` (MV3) · `background.js` (context menus) · `popup.html/js` ·
`options.html/js` (pairing) · `api.js` (shared room client) · `icons/`
