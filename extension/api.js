// StarDesktop AirBridge extension — shared helpers (background, popup, options).
// No remote code; talks only to the paired room URL on the LAN.
'use strict';

// ---- pure helpers (unit-tested with node) -----------------------------------
// Normalize a user-typed room address to an origin: "192.168.1.50" ->
// "http://192.168.1.50:8974", "https://airbridge.local:8976/" stays as-is.
function abNormalizeRoomUrl(input) {
  let s = String(input || '').trim();
  if (!s) return '';
  if (!/^[a-z][a-z0-9+.-]*:\/\//i.test(s)) s = 'http://' + s;
  let u;
  try { u = new URL(s); } catch (e) { return ''; }
  if (u.protocol !== 'http:' && u.protocol !== 'https:') return '';
  if (!u.hostname) return '';
  if (!u.port) u.port = u.protocol === 'https:' ? '8976' : '8974';
  return u.origin;
}
function abOriginPattern(roomUrl) {
  const origin = abNormalizeRoomUrl(roomUrl);
  return origin ? origin + '/*' : '';
}
// Build an /api/ext-send payload. Returns null for kinds/URLs the server
// would reject anyway (keeps error messages local and immediate).
function abBuildSendPayload(kind, fields) {
  const f = fields || {};
  const kinds = ['page', 'link', 'selection', 'image', 'clipboard', 'text'];
  if (!kinds.includes(kind)) return null;
  const payload = { kind: kind, title: String(f.title || ''), url: String(f.url || ''),
                    text: String(f.text || '') };
  if (kind === 'page' || kind === 'link' || kind === 'image') {
    if (!/^https?:\/\//i.test(payload.url)) return null;
  }
  if ((kind === 'clipboard' || kind === 'text' || kind === 'selection') && !payload.text) {
    return null;
  }
  return payload;
}
function abPairError(status, body) {
  if (status === 401) return 'Wrong PIN.';
  if (status === 429) return 'Too many PIN attempts — wait and retry.';
  if (status === 403 && body && body.token) {
    return 'Paired, but waiting for host approval (:airbridge approve on the host).';
  }
  if (body && body.error) return String(body.error);
  return 'Pairing failed (HTTP ' + status + '). Is the room on (:airbridge on)?';
}

// ---- chrome.storage + fetch wrappers ----------------------------------------
const AB_STORAGE_KEY = 'airbridgePairing';

function abGetPairing() {
  return new Promise((resolve) => {
    chrome.storage.local.get(AB_STORAGE_KEY, (items) => {
      resolve((items && items[AB_STORAGE_KEY]) || null);
    });
  });
}
function abSetPairing(pairing) {
  return new Promise((resolve) => {
    if (pairing) chrome.storage.local.set({ [AB_STORAGE_KEY]: pairing }, resolve);
    else chrome.storage.local.remove(AB_STORAGE_KEY, resolve);
  });
}
// POST JSON to the room. pairing may be null for /api/ext-pair.
async function abPost(roomUrl, path, payload, token) {
  const headers = { 'Content-Type': 'application/json' };
  if (token) headers['Authorization'] = 'Bearer ' + token;
  const resp = await fetch(roomUrl + path, {
    method: 'POST', headers: headers, body: JSON.stringify(payload)
  });
  let body = null;
  try { body = await resp.json(); } catch (e) { /* non-JSON error page */ }
  return { status: resp.status, ok: resp.ok, body: body };
}
async function abPair(roomUrl, pin, name) {
  const r = await abPost(roomUrl, '/api/ext-pair', { pin: pin, name: name }, null);
  if (r.body && r.body.token) {
    const pairing = { roomUrl: roomUrl, token: r.body.token,
                      room: r.body.room || '', name: name,
                      approved: r.body.approved !== false && r.status === 200 };
    await abSetPairing(pairing);
    return { pairing: pairing, error: r.status === 200 ? '' : abPairError(r.status, r.body) };
  }
  return { pairing: null, error: abPairError(r.status, r.body) };
}
async function abSend(kind, fields) {
  const pairing = await abGetPairing();
  if (!pairing || !pairing.token) {
    return { ok: false, error: 'Not paired yet — open the extension options and pair with the room PIN.' };
  }
  const payload = abBuildSendPayload(kind, fields);
  if (!payload) return { ok: false, error: 'Nothing sendable (needs an http(s) URL or text).' };
  try {
    const r = await abPost(pairing.roomUrl, '/api/ext-send', payload, pairing.token);
    if (r.ok) return { ok: true, body: r.body };
    if (r.status === 401) {
      return { ok: false, error: 'Pairing expired (room restarted?) — pair again in options.' };
    }
    return { ok: false, error: (r.body && r.body.error) || ('Send failed (HTTP ' + r.status + ')') };
  } catch (e) {
    return { ok: false, error: 'Cannot reach the room at ' + pairing.roomUrl + ' — is :airbridge on?' };
  }
}
// Chunked file upload to the vault (same /api/upload-chunk the web UI uses;
// bearer token authorizes it). onProgress(doneBytes, totalBytes).
async function abUploadFile(file, onProgress) {
  const pairing = await abGetPairing();
  if (!pairing || !pairing.token) return { ok: false, error: 'Not paired yet.' };
  const CH = 4 * 1024 * 1024;
  const headers = { 'Authorization': 'Bearer ' + pairing.token };
  try {
    let off = 0;
    const sizeResp = await fetch(pairing.roomUrl + '/api/upload-size?path=&name=' +
      encodeURIComponent(file.name), { headers: headers });
    if (sizeResp.ok) {
      const sj = await sizeResp.json().catch(() => ({ size: 0 }));
      off = sj.size || 0;
      if (off > file.size) off = 0;
    }
    while (off < file.size || file.size === 0) {
      const chunk = file.slice(off, Math.min(file.size, off + CH));
      const resp = await fetch(pairing.roomUrl + '/api/upload-chunk?path=&name=' +
        encodeURIComponent(file.name) + '&offset=' + off + '&total=' + file.size,
        { method: 'POST', headers: headers, body: chunk });
      const j = await resp.json().catch(() => ({}));
      if (resp.status === 409) { off = j.size || 0; continue; }
      if (!resp.ok) return { ok: false, error: j.error || ('Upload failed (HTTP ' + resp.status + ')') };
      off = j.size;
      if (onProgress) onProgress(off, file.size);
      if (file.size === 0) break;
    }
    return { ok: true };
  } catch (e) {
    return { ok: false, error: 'Cannot reach the room at ' + pairing.roomUrl };
  }
}

if (typeof module !== 'undefined' && module.exports) {
  module.exports = { abNormalizeRoomUrl, abOriginPattern, abBuildSendPayload, abPairError };
}
