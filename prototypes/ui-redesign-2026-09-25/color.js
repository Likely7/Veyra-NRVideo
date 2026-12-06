// Color page: Keep the color page structure of the current software (Main Switch/Bright/Color/Curves/Color Mixer/Color Grading/Calibration/LUT), only changing the UI style.
(function () {
  const { h, I, seg, sw, slider, fmt } = window.VY;
  const BANDS = [['red', '#FF5A5A'], ['orange color', '#FF9A3D'], ['yellow', '#F5D547'], ['green', '#4CD964'], ['light green', '#3DD6C8'], ['blue', '#4F8BFF'], ['Purple', '#9B6BFF'], ['magenta', '#FF5AC8']];

  function cslider(app, lab, min, max, step, def, opt = {}) {
    const out = h(`<span class="val">${fmt(def, step)}</span>`);
    const s = slider(def, min, max, step, v => { out.textContent = (v > 0 && opt.center !== false && min < 0 ? '+' : '') + fmt(v, step); app.applyChange(false); }, { center: min < 0 });
    s.style.width = '150px';
    if (opt.grad) s.querySelector('.track').style.background = opt.grad;
    s.addEventListener('reset', () => s.set(def, true));
    const r = h(`<div class="row"><span class="lab">${lab}</span></div>`); r.append(s, out); return r;
  }
  function section(app, name, bit, build, open) {
    const d = h(`<div class="csec${open ? ' open' : ''}"><div class="csec-h"><button class="eye" title="Temporarily bypass this group (A/B comparison)">${I('eye')}</button><b>${name}</b><span class="sp"></span><button class="btn ghost icon rs" title="Restore only this group" style="width:26px;height:26px">${I('reset')}</button><span class="chev">${I('right')}</span></div><div class="acc-b"><div><div class="csec-b"></div></div></div></div>`);
    d.querySelector('.csec-h').onclick = e => { if (e.target.closest('button')) return; d.classList.toggle('open'); };
    const eye = d.querySelector('.eye'); eye.onclick = () => { const off = d.classList.toggle('bypass'); eye.innerHTML = I(off ? 'eyeoff' : 'eye'); app.applyChange(false); };
    build(d.querySelector('.csec-b')); return d;
  }
  function curve(app) {
    const wrap = h(`<div class="curvebox"><div class="curvech"></div><svg viewBox="0 0 200 200" class="curve"><defs><pattern id="cg" width="50" height="50" patternUnits="userSpaceOnUse"><path d="M50 0V50H0" fill="none" stroke="rgba(255,255,255,.08)"/></pattern></defs><rect width="200" height="200" fill="url(#cg)"/><path class="diag" d="M0 200L200 0"/><path class="cv"/></svg></div>`);
    const ch = seg(['RGB', 'red', 'green', 'blue'], 'RGB', v => { stroke = { RGB: '#F3F3F5', red: '#FF5A5A', green: '#4CD964', blue: '#4F8BFF' }[v]; draw(); });
    wrap.querySelector('.curvech').append(ch, h(`<span class="faint" style="font-size:11px">Drag the control point and double-click to delete</span>`));
    const svg = wrap.querySelector('svg'); let stroke = '#F3F3F5';
    const pts = [[0, 0], [.25, .2], [.72, .8], [1, 1]];
    function draw() {
      const P = pts.map(([x, y]) => [x * 200, 200 - y * 200]);
      let d = `M${P[0][0]},${P[0][1]}`;
      for (let i = 0; i < P.length - 1; i++) { const [x0, y0] = P[i], [x1, y1] = P[i + 1], mx = (x0 + x1) / 2; d += ` C${mx},${y0} ${mx},${y1} ${x1},${y1}`; }
      svg.querySelector('.cv').setAttribute('d', d); svg.querySelector('.cv').style.stroke = stroke;
      svg.querySelectorAll('circle').forEach(c => c.remove());
      P.forEach(([x, y], i) => { const c = document.createElementNS('http://www.w3.org/2000/svg', 'circle'); c.setAttribute('cx', x); c.setAttribute('cy', y); c.setAttribute('r', 5); c.dataset.i = i; svg.appendChild(c); });
    }
    svg.addEventListener('pointerdown', e => {
      const c = e.target.closest('circle'); if (!c) return; e.stopPropagation(); const i = +c.dataset.i; svg.setPointerCapture(e.pointerId);
      const mv = ev => { const r = svg.getBoundingClientRect(); const x = Math.max(0, Math.min(1, (ev.clientX - r.left) / r.width)), y = Math.max(0, Math.min(1, 1 - (ev.clientY - r.top) / r.height)); pts[i] = [i === 0 ? 0 : i === pts.length - 1 ? 1 : Math.max(pts[i - 1][0] + .02, Math.min(pts[i + 1][0] - .02, x)), y]; draw(); };
      svg.addEventListener('pointermove', mv); svg.addEventListener('pointerup', () => { svg.removeEventListener('pointermove', mv); app.applyChange(false); }, { once: true });
    });
    draw(); return wrap;
  }
  function wheel(app, name) {
    const w = h(`<div class="wheel"><div class="disc"><span class="puck"></span></div><b>${name}</b><small class="mono">H 0° · S 0</small></div>`);
    const disc = w.querySelector('.disc'), puck = w.querySelector('.puck'), out = w.querySelector('small');
    const setP = (x, y) => { puck.style.left = (50 + x * 50) + '%'; puck.style.top = (50 + y * 50) + '%'; const hue = (Math.atan2(y, x) * 180 / Math.PI + 360) % 360, s = Math.min(1, Math.hypot(x, y)); out.textContent = `H ${Math.round(hue)}° · S ${Math.round(s * 100)}`; };
    disc.addEventListener('pointerdown', e => {
      disc.setPointerCapture(e.pointerId);
      const mv = ev => { const r = disc.getBoundingClientRect(); let x = (ev.clientX - r.left) / r.width * 2 - 1, y = (ev.clientY - r.top) / r.height * 2 - 1; const m = Math.hypot(x, y); if (m > 1) { x /= m; y /= m; } setP(x, y); app.applyChange(false); };
      mv(e); disc.addEventListener('pointermove', mv); disc.addEventListener('pointerup', () => disc.removeEventListener('pointermove', mv), { once: true });
    });
    disc.addEventListener('dblclick', () => setP(0, 0));
    w.appendChild(slider(0, -100, 100, 1, () => app.applyChange(false), { center: true }));
    return w;
  }

  VY.curve = app => curve(app);
  VY.wheels = (app, compact) => { const g = h(`<div class="wheels${compact ? ' compact' : ''}"></div>`); ['shadow', 'mid tone', 'Highlights', 'overall situation'].forEach(z => g.appendChild(wheel(app, z))); return g; };
  VY.mixer = app => {
    const box = h(`<div></div>`);
    const mode = h(`<div class="row"><span class="lab">model</span></div>`);
    const bandsRow = h(`<div class="bands"></div>`), rows = h(`<div></div>`);
    let cur = 0, bw = false;
    const fill = () => {
      rows.innerHTML = '';
      if (bw) rows.appendChild(cslider(app, `${BANDS[cur][0]} · black and white`, -100, 100, 1, 0));
      else rows.append(cslider(app, `${BANDS[cur][0]} · Hue`, -100, 100, 1, 0), cslider(app, `${BANDS[cur][0]} · Saturation`, -100, 100, 1, 0), cslider(app, `${BANDS[cur][0]} · Brightness`, -100, 100, 1, 0));
    };
    mode.appendChild(seg(['HSL', 'black and white'], 'HSL', v => { bw = v === 'black and white'; fill(); app.applyChange(false); }));
    BANDS.forEach(([n, c], i) => { const x = h(`<button class="band${i === 0 ? ' sel' : ''}" title="${n}" style="--c:${c}"></button>`); x.onclick = e => { e.stopPropagation(); cur = i; bandsRow.querySelectorAll('.band').forEach(y => y.classList.toggle('sel', y === x)); fill(); }; bandsRow.appendChild(x); });
    fill(); box.append(mode, bandsRow, rows); return box;
  };
  VY.colorPanel = (app, body) => {
    const top = h(`<div class="ctop"><div class="row" style="min-height:44px"><span class="lab" style="color:var(--v-t1)"><b>Color grading</b><small style="display:block;color:var(--v-t3);font-size:11px">This link does not exist when closed, zero overhead</small></span></div>
      <div class="ctools"></div></div>`);
    top.querySelector('.row').appendChild(sw(true, v => { body.classList.toggle('disabled', !v); app.applyChange(true); }));
    const tools = top.querySelector('.ctools');
    [['undo', 'Cancel'], ['refresh', 'Redo'], ['copy', 'copy'], ['import', 'Paste']].forEach(([ic, t]) => tools.appendChild(h(`<button class="btn ghost icon" title="${t}">${I(ic)}</button>`)));
    tools.appendChild(h(`<span class="sp"></span>`));
    const hold = h(`<button class="btn">${I('eye')} Press and hold to see the original image</button>`); tools.appendChild(hold);
    tools.appendChild(h(`<button class="btn ghost">${I('reset')}Restore with one click</button>`));
    const pre = h(`<div class="row" style="min-height:40px"><span class="lab">color preset</span></div>`);
    pre.append(app.select('color preset', ['none', 'Movie warm tone', 'cyberneon', 'faded film', { sep: true }, { label: 'Save as preset...' }, { label: 'import.vpcolor...' }, { label: 'export.vpcolor...' }], 'Movie warm tone', null, 150));
    body.append(top, pre);
    body.appendChild(section(app, 'Bright', 0, b => {
      b.append(cslider(app, 'Exposure (EV)', -5, 5, .05, .15), cslider(app, 'Contrast', -100, 100, 1, 12), cslider(app, 'Highlights', -100, 100, 1, -24), cslider(app, 'shadow', -100, 100, 1, 18), cslider(app, 'White', -100, 100, 1, 0), cslider(app, 'black', -100, 100, 1, -6));
    }, true));
    body.appendChild(section(app, 'color', 1, b => {
      b.append(cslider(app, 'Color temperature (relative)', -100, 100, 1, 8, { grad: 'linear-gradient(90deg,#4F8BFF,#ddd,#FFB547)' }), cslider(app, 'tone', -100, 100, 1, 0, { grad: 'linear-gradient(90deg,#4CD964,#ddd,#FF5AC8)' }), cslider(app, 'Vibrance', -100, 100, 1, 10, { grad: 'linear-gradient(90deg,#777,#FF9A3D)' }), cslider(app, 'saturation', -100, 100, 1, 0, { grad: 'linear-gradient(90deg,#777,#FF5A5A)' }));
      b.appendChild(h(`<p class="faint" style="font-size:11px;margin:4px 0 6px">The capture card does not capture white balance, and the color temperature is a relative value.</p>`));
    }, true));
    body.appendChild(section(app, 'curve', 2, b => b.appendChild(curve(app))));
    body.appendChild(section(app, 'Color mixer', 3, b => b.appendChild(VY.mixer(app))));
    body.appendChild(section(app, 'color grading', 4, b => {
      b.append(VY.wheels(app), cslider(app, 'mix', 0, 100, 1, 50), cslider(app, 'balance', -100, 100, 1, 0));
    }));
    body.appendChild(section(app, 'calibration', 5, b => {
      b.appendChild(cslider(app, 'shadow tint', -100, 100, 1, 0));
      [['Red primary color', '#FF5A5A'], ['Green primary color', '#4CD964'], ['blue primary color', '#4F8BFF']].forEach(([n, c]) => b.append(cslider(app, `${n} · Hue`, -100, 100, 1, 0, { grad: `linear-gradient(90deg,#777,${c})` }), cslider(app, `${n} · saturation`, -100, 100, 1, 0)));
    }));
    body.appendChild(section(app, 'LUT', 6, b => {
      const r1 = h(`<div class="row"><span class="lab">3D LUT</span></div>`); r1.append(app.select('LUT', ['Not using LUTs', 'Kodak 2383.cube', 'Teal & Orange.cube', { sep: true }, { label: 'Import.cube LUT...' }], 'Kodak 2383.cube', null, 170));
      const r2 = h(`<div class="row"><span class="lab">input space</span></div>`); r2.append(seg(['Cineon log', 'sRGB display reference', 'PQ (HDR)'], 'Cineon log', () => app.applyChange(false)));
      b.append(r1, r2, cslider(app, 'LUT intensity', 0, 100, 1, 100));
    }));
  };
})();
