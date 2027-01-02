// node --test "tests/extension/*.test.mjs": the browser window follows the full screen of a page whose
// sound is captured (tools/chrome-extension/background.js), with a stand-in for `chrome`.
import test from 'node:test';
import assert from 'node:assert/strict';

const kept = {};
let window_ = { state: 'normal' }, changes = [], badge = '', listener;
const begins = [];
const soon = value => new Promise(resolve => setTimeout(resolve, 2, value));
globalThis.chrome = {
  tabCapture: { onStatusChanged: { addListener: f => { listener = f; } } },
  storage: { session: {
    get: key => soon(key in kept ? { [key]: kept[key] } : {}),
    set: values => soon(Object.assign(kept, values)),
    remove: key => soon(delete kept[key])
  } },
  runtime: { onStartup: { addListener: f => begins.push(f) }, onInstalled: { addListener: f => begins.push(f) } },
  action: { setBadgeText: async ({ text }) => { badge = text; } },
  tabs: { get: () => soon({ windowId: 7 }) },
  windows: {
    get: () => soon({ ...window_ }),
    update: async (id, { state }) => {
      await soon();
      if (!window_) throw new Error('No window');
      changes.push([id, state]); window_.state = state;
    }
  }
};
await import('../../tools/chrome-extension/background.js');

const run = async (state, ...events) => {
  window_ = { state }; changes = [];
  for (const [status, fullscreen] of events) listener({ status, fullscreen, tabId: 1 });
  await new Promise(resolve => setTimeout(resolve, 80));
  assert.deepEqual(kept, {}, 'nothing left over for the next time');
  return changes;
};

test('follows into full screen and back to the earlier state', async () => {
  assert.deepEqual(await run('maximized', ['active', false], ['active', true], ['active', false]), [[7, 'fullscreen'], [7, 'maximized']]);
});
test('the icon shows that the sound is delayed', () => {
  listener({ status: 'active', fullscreen: false, tabId: 1 });
  assert.notEqual(badge, '');
  listener({ status: 'stopped', fullscreen: false, tabId: 1 });
  assert.equal(badge, '');
  assert.equal(begins.length, 2);
  for (const begin of begins) {   // the browser was closed or the extension reloaded meanwhile
    badge = '延';
    begin();
    assert.equal(badge, '');
  }
});
test('leaving again at once ends in the earlier state', async () => {
  assert.deepEqual((await run('normal', ['active', true], ['active', false])).at(-1), [7, 'normal']);
});
test('a window in full screen before (F11) is left alone', async () => {
  assert.deepEqual(await run('fullscreen', ['active', true], ['active', false]), []);
});
test('the end of the capture gives the window back', async () => {
  assert.deepEqual(await run('normal', ['active', true], ['stopped', false]), [[7, 'fullscreen'], [7, 'normal']]);
});
test('a window closed in full screen does not disturb the next one', async () => {
  window_ = { state: 'normal' };
  listener({ status: 'active', fullscreen: true, tabId: 1 });
  await new Promise(resolve => setTimeout(resolve, 40));
  window_ = null;
  listener({ status: 'stopped', fullscreen: false, tabId: 1 });
  await new Promise(resolve => setTimeout(resolve, 40));
  assert.deepEqual(await run('normal', ['active', true], ['active', false]), [[7, 'fullscreen'], [7, 'normal']]);
});
