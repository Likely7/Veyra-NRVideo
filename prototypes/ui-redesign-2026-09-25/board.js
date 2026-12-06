// White infinite design board: lays out the Veyra app frames and annotations, handles pan / zoom.
(function () {
  const board = document.getElementById('board'), world = document.getElementById('world');
  const W = 1280, H = 800, COLX = [0, 1440, 2880], NOTEX = 4320;
  const ROWS = [
    { y: 0, title: 'Home page and minimalist mode', sub: 'The minimalist mode is specially used for watching movies: the window is adapted to the video frame (21:9 will only display 21:9, without upper and lower black bars), and half of the large rounded playback bar is pressed against the bottom edge of the screen. When the mouse touches the top, a switching bar pops up.' },
    { y: 1250, title: 'Source window', sub: 'Windows for each of the three entrances to the home page. The existing "Limited Input Frame Rate" (device frame rate) has been added to the capture card "Rhythm".' },
    { y: 2500, title: 'Subtitles and audio tracks', sub: 'Open the "Settings..." at the bottom of the subtitles and audio track menus on the playback bar.' },
    { y: 3750, title: 'Professional · List Mode', sub: 'Standard link, fixed order. The bottom readout is within the indented window, and the frame rate area reads "Show fps" followed by "Submit." The frame generation pages are rearranged according to existing software capabilities.' },
    { y: 5000, title: 'Default', sub: 'Save as: List the content to be saved and then name it. Management: Rename, copy, delete, set as startup default. List presets are separate from node presets.' },
    { y: 6250, title: 'Professional · Node Mode', sub: 'Independent second set of links and presets, confirm before switching. The readings are displayed in the empty space at the bottom of the screen, with each node marked with time, and the colored bar at the bottom splits the entire link time by node. After the nodes are put down, they will be pushed apart automatically and will not be crowded together.' },
    { y: 7650, title: 'Export and setup', sub: 'Export can only be selected from the presets (list or node presets), and the code rate can be filled in as desired. The capture card page has been removed from the setup.' }
  ];
  const FRAMES = [
    { id: 'f-home', row: 0, col: 0, label: 'front page', small: 'Logo back here', cfg: { page: 'home' } },
    { id: 'f-min', row: 0, col: 1, label: 'Minimalist · 2.39:1 video', small: 'Window adapted to frame', cfg: { page: 'min', aspect: 2.39 } },
    { id: 'f-min169', row: 0, col: 2, label: 'Minimalist · 16:9 Video', small: 'The top switching bar has popped up', cfg: { page: 'min', aspect: 16 / 9, dockPinned: true } },
    { id: 'f-cap', row: 1, col: 0, label: 'capture card', small: '', cfg: { page: 'home', dialog: 'capture' } },
    { id: 'f-ps5', row: 1, col: 1, label: 'PS5 streaming', small: '', cfg: { page: 'home', dialog: 'ps5' } },
    { id: 'f-scr', row: 1, col: 2, label: 'screen capture', small: '', cfg: { page: 'home', dialog: 'screen' } },
    { id: 'f-sub', row: 2, col: 0, label: 'Subtitle settings', small: '', cfg: { page: 'min', dialog: 'subtitle' } },
    { id: 'f-aud', row: 2, col: 1, label: 'Audio/track settings', small: '', cfg: { page: 'min', dialog: 'audio' } },
    { id: 'f-pro', row: 3, col: 0, label: 'Professional · image quality', small: 'Fixed order · NR stackup', cfg: { page: 'pro' } },
    { id: 'f-fg', row: 3, col: 1, label: 'Professional · frame generation', small: 'According to existing functions', cfg: { page: 'pro', tab: 'fg' } },
    { id: 'f-color', row: 3, col: 2, label: 'Professional · Color', small: 'Inherit existing palette', cfg: { page: 'pro', tab: 'color' } },
    { id: 'f-save', row: 4, col: 0, label: 'Save as default', small: '', cfg: { page: 'pro', dialog: 'savePresetList' } },
    { id: 'f-manage', row: 4, col: 1, label: 'Manage presets', small: '', cfg: { page: 'pro', dialog: 'managePresetsList' } },
    { id: 'f-tonode', row: 4, col: 2, label: 'Switch to node mode', small: 'Confirm pop-up window', cfg: { page: 'pro', dialog: 'toNode' } },
    { id: 'f-node', row: 5, col: 0, label: 'Professional · Node', small: 'Experiment · Single link', cfg: { page: 'node', proView: 'node' }, wide: true },
    { id: 'f-exp', row: 6, col: 0, label: 'Export', small: 'Export by default', cfg: { page: 'exp' } },
    { id: 'f-set', row: 6, col: 1, label: 'Setting', small: '', cfg: { page: 'set' } }
  ];
  const NOTES = [
    { row: 0, y: 0, kind: '', title: 'minimalist mode', body: '<ul><li>When entering, the screen expands from the middle, and the window is highly flexible and transitions to the video frame.</li><li>When there is no video source, the screen is completely black.</li><li>Play bar: cover and title on the left, subtitles/rewind/play/forward/audio track and progress bar in the middle, presets, volume, and full screen on the right.</li><li>Performance readings removed.</li></ul>' },
    { row: 0, y: 380, kind: 'tech', title: 'technical constraints', body: 'In real software, the window size follows the frame, and you need to read the aspect ratio when opening the file and then adjust the window; capture cards and games are generally 16:9. The play bar must be pressed on the video and must be made into a small independent window (same as the full-screen control bar).' },
    { row: 1, y: 0, kind: '', title: 'capture card', body: 'Fill in the existing panel but missed in the previous version: limiting the input frame rate (device frame rate, 0 = inherited format), converting to SDR display, flipping the picture up and down, Dolby / DTS bit stream.' },
    { row: 3, y: 0, kind: '', title: 'frame generation page (versus existing software)', body: '<ul><li>The frame generation mode only has DLSS frame generation, Intel XeSS · Experimental; AMD FSR frame generation remains hidden.</li><li>Magnification: DLSS up to 6X; XeSS up to 4X.</li><li>Strict frame generation rhythm = frame synchronization, default off.</li><li>Optical flow sources, AMD performance profiles, motion estimation quality, content pacing.</li><li>Low-latency queue, display synchronization, output upper limit (off/follow monitor/custom, customizable to fill in any frame rate).</li><li>How to enable Smooth Motion.</li></ul>' },
    { row: 3, y: 470, kind: '', title: 'Frame rate reading', body: '"Show fps" comes first, followed by "submit fps". Note: The display frame rate must be able to obtain the system display event to be the real value. If it cannot be obtained, it should be marked as "untested" and the submitted frame rate cannot be used instead.' },
    { row: 4, y: 0, kind: '', title: 'Default process', body: '<ul><li>"Default" menu in the upper right corner of the professional page → Save as / Manage.</li><li>Save as will first list the summary of each effect and parameter currently in use, and then fill in the name. If the name is the same, you will be prompted to overwrite it.</li><li>Switch between list presets/node presets at the top of the management page. Built-in presets can only be copied and cannot be deleted.</li></ul>' },
    { row: 5, y: 0, kind: '', title: 'Node mode added', body: '<ul><li>The originally empty space at the bottom of the screen displays: input, output, display fps, submit fps, queue, and total link time.</li><li>The time consumption of this node is displayed on the right side of the title bar of each node; "Not connected" is displayed for those that are not connected.</li><li>Bottom colored bar: each segment color = node color, length = elapsed time, twill = remaining budget. Clicking on a segment will locate the node.</li><li>Color correction node with all parameters: Brightness, Color, Curves, Mixer, Color Grading, Calibration, LUTs, collapsed into groups.</li><li>After dropping the node, the suppressed node will pop up (originally only the output node will).</li></ul>' },
    { row: 5, y: 560, kind: 'tech', title: 'Two sets of links', body: 'Lists and nodes are two independent sets of configurations and presets. The switch requires confirmation and the processing chain will be rebuilt. When switching back to the list, the original settings of the list are restored; the node chain is retained until the next time.' },
    { row: 6, y: 0, kind: '', title: 'Export', body: 'Export no longer sets frame generation or effects separately: directly select a preset (list or node), and save the preset if there is no suitable one. You can drag the slider for the code rate, or you can directly enter any value.' }
  ];
  const apps = [];
  const frameEls = {};
  ROWS.forEach(r => {
    const t = document.createElement('div'); t.className = 'section-title';
    t.style.left = '0px'; t.style.top = (r.y - 170) + 'px';
    t.innerHTML = `${r.title}<span>${r.sub}</span>`; world.appendChild(t);
  });
  FRAMES.forEach(f => {
    const el = document.createElement('div'); el.className = 'frame'; el.id = f.id;
    el.style.left = COLX[f.col] + 'px'; el.style.top = ROWS[f.row].y + 'px'; el.style.width = (f.wide ? 1600 : W) + 'px'; el.style.height = (f.wide ? 1150 : H) + 'px';
    el.innerHTML = `<div class="frame-label">${f.label}${f.small ? `<small>${f.small}</small>` : ''}</div>`;
    world.appendChild(el); frameEls[f.id] = el;
    const app = window.VeyraApp(el, Object.assign({}, f.cfg));
    if (f.wide) { app.root.style.width = '1600px'; app.root.style.height = '1150px'; }
    app.root.classList.add('frame-shadow'); apps.push(app);
  });
  NOTES.forEach(n => {
    const el = document.createElement('div'); el.className = 'note' + (n.kind ? ' ' + n.kind : '');
    el.style.left = NOTEX + 'px'; el.style.top = (ROWS[n.row].y + n.y) + 'px';
    el.innerHTML = `<b>${n.title}</b>${n.body}`; world.appendChild(el);
  });
  const cover = document.createElement('div'); cover.className = 'section-title';
  cover.style.left = '0px'; cover.style.top = '-420px';
  cover.innerHTML = `Veyra New Interface Prototype · Version 3<span>The minimalist mode is changed to a cinema window adapted to the frame; the frame generation page compares with existing functions; a new preset is saved as / manage; the node mode is completely separated from the list, with time-consuming readings and color time-consuming bars added; export is changed to by preset. All data are examples, and images are placeholder images generated by the program.</span>`;
  world.appendChild(cover);

  // ---------- pan / zoom ----------
  const v = { x: 0, y: 0, k: .5 };
  const zv = document.getElementById('zoomv');
  const apply = () => { world.style.transform = `translate(${v.x}px,${v.y}px) scale(${v.k})`; board.style.backgroundPosition = `${v.x}px ${v.y}px`; board.style.backgroundSize = `${24 * v.k}px ${24 * v.k}px`; zv.textContent = Math.round(v.k * 100) + '%'; };
  const zoomAt = (k, cx, cy) => { k = Math.max(.12, Math.min(2.5, k)); v.x = cx - (cx - v.x) * k / v.k; v.y = cy - (cy - v.y) * k / v.k; v.k = k; apply(); };
  let anim;
  const animateTo = (tx, ty, tk, ms = 650) => {
    cancelAnimationFrame(anim); const s = { ...v }, t0 = performance.now();
    const ease = t => 1 - Math.pow(1 - t, 4);
    const f = now => { const t = Math.min(1, (now - t0) / ms), e = ease(t); v.x = s.x + (tx - s.x) * e; v.y = s.y + (ty - s.y) * e; v.k = s.k + (tk - s.k) * e; apply(); if (t < 1) anim = requestAnimationFrame(f); };
    anim = requestAnimationFrame(f);
  };
  const fitRect = (x, y, w, h, pad = 60, top = 110) => {
    const bw = innerWidth, bh = innerHeight; const k = Math.min(1.1, (bw - pad * 2) / w, (bh - top - pad - 70) / h);
    animateTo((bw - w * k) / 2 - x * k, top + (bh - top - 70 - h * k) / 2 - y * k, k);
  };
  const fitFrame = id => { const f = frameEls[id]; fitRect(parseFloat(f.style.left), parseFloat(f.style.top) - 40, f.offsetWidth, f.offsetHeight + 40, 40, 90); };
  const fitAll = () => fitRect(-40, -440, NOTEX + 380, ROWS[ROWS.length - 1].y + H + 480, 40, 80);

  board.addEventListener('wheel', e => {
    if (e.target.closest('.vy .canvas,.vy .insp-body,.vy .setbody,.vy .insp-mini')) {
      const sc = e.target.closest('.insp-body,.setbody,.insp-mini'); if (sc && !e.ctrlKey && sc.scrollHeight > sc.clientHeight) return;
    }
    e.preventDefault(); cancelAnimationFrame(anim);
    if (e.ctrlKey || e.metaKey) zoomAt(v.k * Math.exp(-e.deltaY * .01), e.clientX, e.clientY);
    else { v.x -= e.deltaX; v.y -= e.deltaY; apply(); }
  }, { passive: false });
  const ptrs = new Map(); let pinch = null;
  board.addEventListener('pointerdown', e => {
    if (e.target.closest('.vy')) return;
    cancelAnimationFrame(anim); ptrs.set(e.pointerId, { x: e.clientX, y: e.clientY }); board.setPointerCapture(e.pointerId); board.classList.add('panning');
    if (ptrs.size === 2) { const [a, b] = [...ptrs.values()]; pinch = { d: Math.hypot(a.x - b.x, a.y - b.y), k: v.k }; }
  });
  board.addEventListener('pointermove', e => {
    if (!ptrs.has(e.pointerId)) return; const p = ptrs.get(e.pointerId);
    if (ptrs.size === 2 && pinch) { ptrs.set(e.pointerId, { x: e.clientX, y: e.clientY }); const [a, b] = [...ptrs.values()]; zoomAt(pinch.k * Math.hypot(a.x - b.x, a.y - b.y) / pinch.d, (a.x + b.x) / 2, (a.y + b.y) / 2); return; }
    v.x += e.clientX - p.x; v.y += e.clientY - p.y; ptrs.set(e.pointerId, { x: e.clientX, y: e.clientY }); apply();
  });
  const end = e => { ptrs.delete(e.pointerId); if (ptrs.size < 2) pinch = null; if (!ptrs.size) board.classList.remove('panning'); };
  board.addEventListener('pointerup', end); board.addEventListener('pointercancel', end);

  // ---------- toolbar ----------
  document.querySelectorAll('[data-f]').forEach(b => b.onclick = () => fitFrame(b.dataset.f));
  document.querySelectorAll('[data-z]').forEach(b => b.onclick = () => { const z = b.dataset.z; if (z === 'all') return fitAll(); zoomAt(v.k * (z === '+' ? 1.25 : .8), innerWidth / 2, innerHeight / 2); });
  document.querySelectorAll('[data-acc]').forEach(b => b.onclick = () => { document.querySelectorAll('[data-acc]').forEach(x => x.setAttribute('aria-pressed', x === b)); apps.forEach(a => a.setAccent(b.dataset.acc)); });
  const mot = document.getElementById('tb-motion');
  const setMotion = on => { mot.setAttribute('aria-pressed', on); apps.forEach(a => a.setReduced(on)); };
  mot.onclick = () => setMotion(mot.getAttribute('aria-pressed') !== 'true');
  try { if (matchMedia('(prefers-reduced-motion: reduce)').matches) setMotion(true); } catch (e) { }

  apply();
  requestAnimationFrame(() => innerWidth < 900 ? fitFrame('f-min') : fitAll());
})();
