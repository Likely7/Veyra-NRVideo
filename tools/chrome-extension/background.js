// While the sound of a tab is captured, Chrome keeps the page's full screen inside the
// tab: the video would no longer fill the screen. The window follows it instead, and
// gets its earlier state back with the page. A window that already was in full screen
// (F11) is left alone.
async function follow(info) {
  const { full } = await chrome.storage.session.get('full');
  if (info.status === 'active' && info.fullscreen) {
    if (full) return;
    const { windowId } = await chrome.tabs.get(info.tabId);
    const { state } = await chrome.windows.get(windowId);
    if (state === 'fullscreen') return;
    await chrome.storage.session.set({ full: { windowId, state } });
    await chrome.windows.update(windowId, { state: 'fullscreen' });
  } else if (full) {
    await chrome.storage.session.remove('full');
    await chrome.windows.update(full.windowId, { state: full.state });
  }
}

// One after the other: leaving again at once must not overtake the entering. A window
// or tab closed meanwhile is no error.
let last = Promise.resolve();
// The icon shows that the sound is being delayed: it can also end by itself, and with
// the browser or the extension, which then tell nobody.
const show = text => chrome.action.setBadgeText({ text }).catch(() => {});
chrome.runtime.onStartup.addListener(() => show(''));
chrome.runtime.onInstalled.addListener(() => show(''));
chrome.tabCapture?.onStatusChanged.addListener(info => {
  show(info.status === 'active' ? '延' : '');
  last = last.then(() => follow(info)).catch(() => {});
});
