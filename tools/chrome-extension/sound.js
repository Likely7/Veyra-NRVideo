// Offscreen page: the captured sound of one tab -> delay -> speakers. The sound never
// leaves the browser; Veyra only says how late its picture is. When this page closes,
// for whatever reason, the browser gives the tab its own sound back.
import { POLL_MS, Follow, askVeyra, step } from './sound-logic.js';

const endpoint = 'http://127.0.0.1:18765';
let playing = null, started = false;

function setDelay(targetMs) {
  const { context, lines } = playing;
  const now = context.currentTime, from = lines[playing.line], time = from.delay.delayTime, present = time.value;
  const plan = step(present * 1000, playing.delayMs, targetMs);
  if (plan.kind === 'stay') return;
  if (plan.kind === 'glide') {
    time.cancelScheduledValues(now);
    time.setValueAtTime(present, now);
    time.linearRampToValueAtTime(targetMs / 1000, now + plan.seconds);
  } else {
    playing.line = 1 - playing.line;
    const to = lines[playing.line];
    to.delay.delayTime.cancelScheduledValues(now);
    to.delay.delayTime.setValueAtTime(targetMs / 1000, now);
    for (const [line, level] of [[from, 0], [to, 1]]) {
      line.gain.gain.setValueAtTime(1 - level, now);
      line.gain.gain.linearRampToValueAtTime(level, now + plan.seconds);
    }
  }
  playing.delayMs = targetMs;
}

function stop() {
  clearInterval(playing?.timer);
  playing?.stream.getTracks().forEach(track => track.stop());
  playing = null;
  window.close();
}

async function start({ streamId, tabId, delayMs }) {
  const stream = await navigator.mediaDevices.getUserMedia({
    audio: {
      mandatory: {
        chromeMediaSource: 'tab', chromeMediaSourceId: streamId,
        echoCancellation: false, noiseSuppression: false, autoGainControl: false
      }
    },
    video: false
  });
  const context = new AudioContext({ latencyHint: 'interactive' });
  const source = context.createMediaStreamSource(stream);
  const lines = [1, 0].map(level => {
    const delay = new DelayNode(context, { maxDelayTime: 2, delayTime: delayMs / 1000 });
    const gain = new GainNode(context, { gain: level });
    source.connect(delay).connect(gain).connect(context.destination);
    return { delay, gain };
  });
  const follow = new Follow();
  let heard = 0;
  playing = { tabId, stream, context, lines, line: 0, delayMs };
  stream.getAudioTracks()[0].onended = stop;   // the tab was closed
  playing.timer = setInterval(async () => {
    const now = context.currentTime, moved = now > heard;   // not when its output has failed
    heard = now;
    const next = follow.next(await askVeyra(endpoint), moved);
    if (!playing || next === null) return;
    if (next === 'stop') stop();
    else setDelay(next);
  }, POLL_MS);
}

chrome.runtime.onMessage.addListener((message, sender, reply) => {
  if (message.to !== 'sound') return;
  if (message.do === 'state') reply(playing && { tabId: playing.tabId, delayMs: playing.delayMs });
  if (message.do === 'stop') { reply(true); stop(); }
  if (message.do === 'start' && started) reply('已经在延后声音');   // one tab, and this page closes after it
  else if (message.do === 'start') {
    started = true;
    start(message).then(() => reply(true), error => { reply(String(error)); stop(); });
    return true;
  }
});
