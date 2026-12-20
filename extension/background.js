// StarDesktop AirBridge extension — MV3 background service worker.
// Context menus send page/link/selection/image to the paired room.
// Image sends the image URL (a .url shortcut lands in the vault + a chat
// message); use the popup file picker for binary uploads.
'use strict';
importScripts('api.js');

const MENUS = [
  { id: 'ab-page', title: 'Send page to AirBridge room', contexts: ['page'] },
  { id: 'ab-link', title: 'Send link to AirBridge room', contexts: ['link'] },
  { id: 'ab-selection', title: 'Send selection to AirBridge room', contexts: ['selection'] },
  { id: 'ab-image', title: 'Send image to AirBridge room', contexts: ['image'] }
];

function abCreateMenus() {
  chrome.contextMenus.removeAll(() => {
    for (const m of MENUS) chrome.contextMenus.create(m);
  });
}
chrome.runtime.onInstalled.addListener(abCreateMenus);
chrome.runtime.onStartup.addListener(abCreateMenus);

function abBadge(text, color) {
  chrome.action.setBadgeText({ text: text });
  chrome.action.setBadgeBackgroundColor({ color: color });
  setTimeout(() => chrome.action.setBadgeText({ text: '' }), 3000);
}

chrome.contextMenus.onClicked.addListener(async (info, tab) => {
  let result;
  if (info.menuItemId === 'ab-page') {
    result = await abSend('page', {
      title: (tab && tab.title) || '', url: info.pageUrl || (tab && tab.url) || ''
    });
  } else if (info.menuItemId === 'ab-link') {
    result = await abSend('link', {
      title: info.linkUrl || '', url: info.linkUrl || '',
      text: info.selectionText || ''
    });
  } else if (info.menuItemId === 'ab-selection') {
    result = await abSend('selection', {
      title: (tab && tab.title) || '', url: info.pageUrl || '',
      text: info.selectionText || ''
    });
  } else if (info.menuItemId === 'ab-image') {
    result = await abSend('image', {
      title: 'Image from ' + ((tab && tab.title) || 'page'),
      url: info.srcUrl || ''
    });
  } else {
    return;
  }
  // Badge feedback only — no notifications permission needed.
  if (result && result.ok) abBadge('OK', '#238636');
  else abBadge('!', '#b62324');
});
