// StarDesktop AirBridge extension — options / pairing page.
'use strict';

const $ = (id) => document.getElementById(id);
function setStatus(text) { $('status').textContent = text; }

async function refresh() {
  const pairing = await abGetPairing();
  if (pairing && pairing.token) {
    $('roomUrl').value = pairing.roomUrl || '';
    $('name').value = pairing.name || '';
    setStatus('Paired with ' + (pairing.room || 'room') + ' at ' + pairing.roomUrl +
      (pairing.approved === false ? ' — waiting for host approval.' : '.'));
  } else {
    setStatus('Not paired.');
  }
}

$('pair').addEventListener('click', async () => {
  const roomUrl = abNormalizeRoomUrl($('roomUrl').value);
  if (!roomUrl) { setStatus('Enter a valid room address, e.g. 192.168.1.50'); return; }
  $('roomUrl').value = roomUrl;
  // Ask for host permission for exactly this room origin (optional_host_permissions).
  const pattern = abOriginPattern(roomUrl);
  let granted = false;
  try { granted = await chrome.permissions.request({ origins: [pattern] }); }
  catch (e) { granted = false; }
  if (!granted) {
    setStatus('Host permission for ' + pattern + ' was not granted — pairing needs it to reach the room.');
    return;
  }
  setStatus('Pairing…');
  const name = $('name').value.trim() || 'Chrome extension';
  try {
    const r = await abPair(roomUrl, $('pin').value.trim(), name);
    if (r.pairing && !r.error) {
      setStatus('Paired with ' + (r.pairing.room || 'room') + ' at ' + roomUrl + '.');
    } else {
      setStatus(r.error || 'Pairing failed.');
    }
  } catch (e) {
    setStatus('Cannot reach ' + roomUrl + ' — is the room on (:airbridge on) and on this Wi-Fi?');
  }
});

$('unpair').addEventListener('click', async () => {
  const pairing = await abGetPairing();
  if (pairing && pairing.token) {
    try { await abPost(pairing.roomUrl, '/api/leave', {}, pairing.token); } catch (e) { /* room may be off */ }
  }
  await abSetPairing(null);
  setStatus('Unpaired. Token removed from this browser.');
});

refresh();
