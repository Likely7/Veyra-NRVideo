// node --test "tests/extension/*.test.mjs"
import test from 'node:test';
import assert from 'node:assert/strict';
import { Follow, askVeyra, note, step } from '../../tools/chrome-extension/sound-logic.js';

const ready = (delayMs, needed = true) => ({ ok: true, state: 'ready', needed, delayMs, soundMs: delayMs + 90, pictureMs: delayMs + 90 });

test('small changes stay, medium ones glide, large ones fade', () => {
  assert.equal(step(300, 300, 307).kind, 'stay');
  assert.deepEqual(step(300, 300, 340), { kind: 'glide', seconds: 8 });
  assert.equal(step(340, 340, 300).kind, 'glide');
  assert.equal(step(300, 300, 341).kind, 'fade');
  assert.equal(step(0, 0, 400).kind, 'fade');
});

test('a step during a glide never bends the speed more', () => {
  for (const [present, aim, to] of [[302, 340, 350], [302, 340, 331], [302, 340, 290], [338, 340, 310]]) {
    const plan = step(present, aim, to);
    if (plan.kind === 'glide') assert.ok(Math.abs(to - present) / 1000 / plan.seconds <= 0.005 + 1e-9, `${present} ${aim} ${to}`);
    else assert.equal(plan.kind, 'fade');
  }
  assert.equal(step(302, 340, 343).kind, 'stay', 'already on its way there');
  assert.equal(step(302, 340, 301).kind, 'glide', 'turns back');
});

test('the delay follows the answers', () => {
  const follow = new Follow();
  assert.equal(follow.next(ready(322)), 322);
  assert.equal(follow.next({ ok: true, state: 'measuring' }), null, 'keeps the present delay');
  assert.equal(follow.next(ready(9999)), 1500, 'bounded');
  assert.equal(follow.next(ready(-5)), 0);
  assert.equal(follow.next(ready(0, false)), 0, 'nothing to add for a moment');
  assert.equal(follow.next({ ok: true, state: 'ready', needed: true }), 0, 'a missing number adds nothing');
});

test('the tab gets its own sound back', () => {
  const gone = new Follow();
  assert.deepEqual([null, null, null].map(a => gone.next(a)), [null, null, 'stop'], 'Veyra gone');
  const late = new Follow();
  assert.deepEqual([null, null, ready(100), null, null].map(a => late.next(a)), [null, null, 100, null, null], 'a late answer is forgiven');
  assert.equal(new Follow().next({ ok: true, state: 'off' }), 'stop', 'switched off');
  const idle = new Follow(), answer = { ok: true, state: 'idle' };
  assert.deepEqual(Array.from({ length: 6 }, () => idle.next(answer)), [null, null, null, null, null, 'stop'], 'capture ended');
  const reopened = new Follow();
  for (let i = 0; i < 5; ++i) reopened.next(answer);
  assert.equal(reopened.next(ready(50)), 50);
  assert.equal(reopened.next(answer), null, 'a reopened capture starts counting again');
});

test('faults that take turns end it as well', () => {
  const late = { state: 'late' }, idle = { state: 'idle' }, spare = ready(0, false), measuring = { state: 'measuring' };
  const polls = turns => {
    const follow = new Follow();
    follow.next(ready(200));
    for (let i = 1; i <= 1000; ++i) if (follow.next(turns[i % turns.length]) === 'stop') return i;
    return Infinity;
  };
  assert.ok(polls([null, late]) <= 6);
  assert.ok(polls([late, idle, idle, idle, idle]) <= 8);
  assert.ok(polls([late, ...Array(14).fill(spare)]) <= 22);
  assert.ok(polls([measuring, spare]) <= 40);
  assert.ok(polls([null, late, idle]) <= 9);
  const now = new Follow();
  for (let i = 0; i < 100; ++i) assert.equal(now.next(i % 2 ? late : ready(200)), i % 2 ? null : 200, 'a slow answer now and then is forgiven');
});

test('a delayed sound that stands still ends it', () => {
  const follow = new Follow();
  assert.equal(follow.next(ready(200), false), 200);
  assert.equal(follow.next(ready(200), false), 200);
  assert.equal(follow.next(ready(200), true), 200, 'moves again');
  assert.deepEqual([1, 2, 3].map(() => follow.next(ready(200), false)), [200, 200, 'stop']);
});

test('another captured window ends it', () => {
  const on = (target, answer) => ({ ...answer, target });
  const follow = new Follow();
  assert.equal(follow.next(on('1', ready(200))), 200);
  assert.equal(follow.next(on('1', { state: 'measuring' })), null, 'the same window captured again');
  assert.equal(follow.next(on('1', ready(210))), 210);
  assert.equal(follow.next(on('2', { state: 'measuring' })), 'stop', 'a still window never gets a number');
  const quick = new Follow();
  quick.next(on('1', ready(200)));
  assert.equal(quick.next(on('2', ready(30))), 'stop');
});

test('a delay that is no longer needed ends after 10 s', () => {
  const spare = new Follow(), polls = n => Array.from({ length: n }, () => spare.next(ready(0, false)));
  spare.next(ready(200));
  assert.ok(polls(19).every(next => next === 0));
  assert.equal(spare.next(ready(5)), 5, 'needed again in time');
  assert.ok(polls(19).every(next => next === 0));
  assert.deepEqual(polls(1), ['stop']);
});

test('a busy Veyra is waited for, a closed one is not', async () => {
  const busy = new Follow(), late = { state: 'late' };
  busy.next(ready(200));
  assert.ok(Array.from({ length: 11 }, () => busy.next(late)).every(next => next === null), '5 s');
  assert.equal(busy.next(ready(200)), 200);
  assert.equal(Array.from({ length: 12 }, () => busy.next(late)).at(-1), 'stop');
  const fetchBefore = globalThis.fetch;
  try {
    globalThis.fetch = async (url, { signal }) => new Promise((_, no) => signal.addEventListener('abort', () => no(signal.reason)));
    const keep = setTimeout(() => {}, 2000);
    assert.deepEqual(await askVeyra('http://127.0.0.1:1'), late);
    clearTimeout(keep);
    globalThis.fetch = async () => { throw new TypeError('Failed to fetch'); };
    assert.equal(await askVeyra('http://127.0.0.1:1'), null);
  } finally {
    globalThis.fetch = fetchBefore;
  }
});

test('the popup says what to do next', () => {
  for (const answer of [null, { state: 'late' }, { state: 'off' }, { state: 'idle' }, { state: 'measuring' }]) {
    const shown = note(answer, null, 7);
    assert.equal(shown.enabled, false);
    assert.ok(shown.text.length > 0);
  }
  const offer = note(ready(322), null, 7);
  assert.equal(offer.enabled, true);
  assert.match(offer.text, /412/);
  const enough = note({ state: 'ready', needed: false, delayMs: 0, soundMs: 0, pictureMs: 38 }, null, 7);
  assert.equal(enough.enabled, false);
  assert.match(enough.text, /不需要延后声音/);
  assert.doesNotMatch(enough.text, /错误|失败|无法/);
});

test('playing can always be stopped', () => {
  for (const answer of [null, { state: 'late' }, { state: 'off' }, { state: 'idle' }, { state: 'measuring' }, ready(322), ready(0, false)])
    for (const tab of [7, 8]) {
      const shown = note(answer, { tabId: 7 }, tab);
      assert.equal(shown.enabled, true);
      assert.match(shown.button, /停止/);
    }
});
