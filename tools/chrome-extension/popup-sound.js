// Popup part of the delayed tab sound (sound.js plays it).
import { POLL_MS, askVeyra, note } from './sound-logic.js';

const endpoint = 'http://127.0.0.1:18765';
const section = document.getElementById('sound');
const text = document.getElementById('sound-note');
const button = document.getElementById('sound-go');
let tabId = null, answer = null, playing = null, busy = false;

const tell = message => chrome.runtime.sendMessage({ to: 'sound', ...message }).catch(() => null);

async function refresh() {
  [answer, playing] = await Promise.all([askVeyra(endpoint), tell({ do: 'state' })]);
  if (busy) return;
  const shown = note(answer, playing, tabId);
  text.textContent = shown.text;
  text.className = '';
  button.textContent = shown.button;
  button.disabled = !shown.enabled;
}

async function start() {
  const streamId = await chrome.tabCapture.getMediaStreamId({ targetTabId: tabId });
  if (!await chrome.offscreen.hasDocument())
    await chrome.offscreen.createDocument({ url: 'sound.html', reasons: ['USER_MEDIA'], justification: '延后播放标签页的声音' });
  const result = await tell({ do: 'start', streamId, tabId, delayMs: answer.delayMs });
  if (result !== true) throw new Error(result || '没有回应');
}

button.addEventListener('click', async () => {
  busy = button.disabled = true;
  let failed = '';
  try {
    if (playing) await tell({ do: 'stop' });
    else await start();
  } catch (error) {
    failed = '无法取得这个标签页的声音：' + (error.message || error);
  }
  busy = false;
  await refresh();
  if (failed) { text.textContent = failed; text.className = 'err'; }
});

if (chrome.tabCapture && chrome.offscreen?.hasDocument) {
  [{ id: tabId }] = await chrome.tabs.query({ active: true, currentWindow: true });
  section.hidden = false;
  await refresh();
  setInterval(() => { if (!busy && text.className !== 'err') refresh(); }, POLL_MS);
}
