// Decisions of the delayed tab sound, without any browser object (tests/extension).
export const POLL_MS = 500;
const MISSES = 3;       // nobody answers, Veyra is gone: the tab's own sound is back within 2 s
const LATE_POLLS = 12;  // Veyra is there but busy, for instance opening a dialog
const IDLE_POLLS = 6;   // no captured picture for 3 s
const SPARE_POLLS = 20; // no delay needed for 10 s: the capture's own 0.1 s would stay for nothing
const SILENT_POLLS = 3; // the delayed sound stands still: the tab would stay mute
const DEAD_BAND_MS = 8, GLIDE_MS = 40, GLIDE_SPEED = 0.005;

// How to get to another delay. Small steps bend the speed by 0.5 %, larger ones fade
// between two delays, so neither leaves a hole. `presentMs` is still on its way to
// `aimMs` while an earlier step lasts.
export function step(presentMs, aimMs, toMs) {
  if (Math.abs(toMs - aimMs) < DEAD_BAND_MS) return { kind: 'stay' };
  const change = Math.abs(toMs - presentMs);
  if (change <= GLIDE_MS) return { kind: 'glide', seconds: change / 1000 / GLIDE_SPEED };
  return { kind: 'fade', seconds: 0.04 };
}

// Veyra's answers, one per poll (null: none came), and whether the delayed sound moved
// on since the last one. Returns the delay to play with, null to keep the present one,
// or 'stop' to give the tab its own sound back.
// The sound belongs to one captured window: another one has nothing to do with it.
// Each fault is counted until an answer shows that it has passed: a different fault in
// between does not, or two that take turns would never end it.
export class Follow {
  #target;
  #silent = 0;
  #count = { gone: 0, late: 0, idle: 0, spare: 0 };
  #lasts(fault, polls) { return ++this.#count[fault] >= polls ? 'stop' : null; }
  next(answer, moved = true) {
    this.#silent = moved ? 0 : this.#silent + 1;
    if (this.#silent >= SILENT_POLLS) return 'stop';
    if (!answer) return this.#lasts('gone', MISSES);
    if (answer.state === 'late') return this.#lasts('late', LATE_POLLS);
    if (answer.state === 'off') return 'stop';
    if (answer.state === 'idle') return this.#lasts('idle', IDLE_POLLS);
    this.#target ??= answer.target;
    if (answer.target !== this.#target) return 'stop';
    Object.assign(this.#count, { gone: 0, late: 0, idle: 0 });   // it captures this window
    if (answer.state === 'ready' && !answer.needed) return this.#lasts('spare', SPARE_POLLS) ?? 0;
    if (answer.state !== 'ready') return null;
    this.#count.spare = 0;
    return Number.isFinite(answer.delayMs) ? Math.min(Math.max(answer.delayMs, 0), 1500) : 0;
  }
}

// What the popup says. `playing`: null, or { tabId } of the delayed tab.
export function note(answer, playing, tabId) {
  const stop = { button: '停止，恢复原来的声音', enabled: true };
  if (playing && playing.tabId !== tabId) return { ...stop, text: '正在延后另一个标签页的声音' };
  const start = { button: '让声音跟随画面', enabled: false };
  const base = playing ? stop : start;
  if (!answer) return { ...base, text: '没有连上 Veyra，请先打开' };
  if (answer.state === 'off') return { ...base, text: '请先在 Veyra 的「屏幕捕获」里打开「浏览器声音跟随画面延迟」' };
  if (answer.state === 'idle') return { ...base, text: '请先用 Veyra 捕获这个浏览器窗口' };
  if (answer.state === 'late') return { ...base, text: 'Veyra 正忙，稍等一下…' };
  if (answer.state !== 'ready') return { ...base, text: '正在测量画面延迟…请让视频播放着' };
  if (!answer.needed)
    return { ...base, text: `画面晚 ${answer.pictureMs} 毫秒，现在不需要延后声音` + (playing ? '，很快会恢复原来的声音' : '') };
  if (playing) return { ...stop, text: `画面晚 ${answer.pictureMs} 毫秒，声音晚 ${answer.soundMs} 毫秒` };
  return { ...start, enabled: true, text: `画面晚 ${answer.pictureMs} 毫秒，点一下让声音晚 ${answer.soundMs} 毫秒` };
}

export async function askVeyra(endpoint) {
  try {
    const response = await fetch(endpoint + '/sound-delay', { cache: 'no-store', signal: AbortSignal.timeout(400) });
    return response.ok ? await response.json() : null;
  } catch (error) {
    return error.name === 'TimeoutError' ? { state: 'late' } : null;
  }
}
