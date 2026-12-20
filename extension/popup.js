// StarDesktop AirBridge extension — popup.
'use strict';

const $ = (id) => document.getElementById(id);
function setStatus(text) { $('status').textContent = text; }

async function refreshRoom() {
  const pairing = await abGetPairing();
  $('room').textContent = pairing && pairing.token
    ? (pairing.room || 'Room') + ' · ' + pairing.roomUrl +
      (pairing.approved === false ? ' · waiting host approval' : '')
    : 'Not paired — open Pairing / options below.';
}

$('sendTab').addEventListener('click', async () => {
  setStatus('Sending…');
  const tabs = await chrome.tabs.query({ active: true, currentWindow: true });
  const tab = tabs && tabs[0];
  if (!tab || !tab.url) { setStatus('No active tab URL.'); return; }
  const r = await abSend('page', { title: tab.title || '', url: tab.url });
  setStatus(r.ok ? 'Sent to room.' : r.error);
});

$('sendClip').addEventListener('click', async () => {
  setStatus('Reading clipboard…');
  let text = '';
  try { text = await navigator.clipboard.readText(); }
  catch (e) { setStatus('Clipboard read blocked: ' + e.message); return; }
  if (!text) { setStatus('Clipboard is empty.'); return; }
  const r = await abSend('clipboard', { text: text });
  setStatus(r.ok ? 'Clipboard sent to room.' : r.error);
});

$('upload').addEventListener('click', async () => {
  const files = $('file').files;
  if (!files || !files.length) { setStatus('Pick file(s) first.'); return; }
  for (const file of files) {
    setStatus('Uploading ' + file.name + '…');
    const r = await abUploadFile(file, (done, total) => {
      setStatus('Uploading ' + file.name + ' ' +
        Math.round(done * 100 / Math.max(1, total)) + '%');
    });
    if (!r.ok) { setStatus(r.error); return; }
  }
  setStatus('Upload complete — in the room vault.');
});

$('options').addEventListener('click', (e) => {
  e.preventDefault();
  chrome.runtime.openOptionsPage();
});

refreshRoom();
