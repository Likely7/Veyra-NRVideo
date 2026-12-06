// Pages: Export (exp), Set (set)
(function () {
  const { h, I, R, scene, seg, sw, slider, PAGES, clamp } = window.VY;

  // ======================= Export =======================
  PAGES.exp = app => {
    const el = h(`<section class="exp" aria-label="Export">
      <header class="pro-head" data-in style="--d:0"><span class="h2">Export</span><span class="faint">Export by selected preset (list or node preset) and continue viewing during export</span><span class="sp"></span><button class="btn">${I('plus')}Add file</button></header>
      <div class="card queue" data-in style="--d:1"><span class="eyebrow" style="padding:4px 4px 6px">Queue · 3</span></div>
      <div class="video" data-in style="--d:2"><div class="compare"></div></div>
      <div class="card trim" data-in style="--d:3"><div style="display:flex;justify-content:space-between;font-size:12px"><span class="muted">Export range</span><span class="mono">00:12:30 — 01:56:20 · 1:43:50</span></div><div class="trimrail"><canvas></canvas><div class="win"></div></div></div>
      <aside class="card outset" data-in style="--d:2">
        <span class="h3">Output settings</span>
        <div class="row"><span class="lab">type</span><span data-s1></span></div>
        <div class="row"><span class="lab">coding</span><span data-s2></span></div>
        <div class="row"><span class="lab">resolution</span><span data-s3></span></div>
        <div class="row"><span class="lab">Code rate</span><span data-rate></span></div>
        <div class="row"><span class="lab">rate control</span><span data-s5></span></div>
        <div class="row"><span class="lab">Enhance preset</span><span data-preset></span></div>
        <div class="pinfo" data-pinfo></div>
        <div class="row"><span class="lab">audio track</span><span class="muted" style="font-size:12px">Copy as is · TrueHD 7.1</span></div>
        <div class="row"><span class="lab">save to</span><button class="select"><span>D:\\Veyra export</span>${I('folder')}</button></div>
        <div class="go"><div style="display:flex;justify-content:space-between;font-size:12px"><span class="muted" data-eta>Estimated time 38 minutes · Approx. 9.8 GB</span><span class="mono" data-pct></span></div><div class="big-prog"><u></u></div><button class="btn primary" data-start style="height:42px;justify-content:center">${I('upload')}Start export</button></div>
      </aside></section>`);
    const q = el.querySelector('.queue');
    [['Dune.Part.Two.2160p.mkv', '4K HEVC · 2:46:10', 0, 1, 'sel'], ['Cyberpunk Record_0918.mp4', '1080p H.264 · 0:18:41', 100, 2, ''], ['Screenshot_night scene.png', 'PNG · 1920×1080', 100, 0, '']].forEach(([n, m, p, pal, c]) => {
      const it = h(`<div class="qitem ${c}"><div style="position:relative;width:64px;height:40px;border-radius:7px;overflow:hidden;flex:none"></div><div class="m"><b>${n}</b><small>${m}${p === 100? ' · Completed' : ''}</small><div class="qprog"><u style="width:${p}%"></u></div></div></div>`);
      it.firstElementChild.appendChild(scene(5 + pal, pal)); it.onclick = () => { q.querySelectorAll('.qitem').forEach(x => x.classList.toggle('sel', x === it)); }; q.appendChild(it);
    });
    const cmp = el.querySelector('.compare'); const a = scene(9, 1), b = scene(9, 1); b.style.filter = 'contrast(1.12) saturate(1.2)'; a.style.filter = 'blur(1.4px) saturate(.85)';
    const clip = h(`<div style="position:absolute;inset:0;clip-path:inset(0 50% 0 0)"></div>`); clip.appendChild(a); cmp.append(b, clip, h(`<span class="lb" style="left:10px">original painting</span>`), h(`<span class="lb" style="right:10px">After enhancement (preview)</span>`));
    const cut = h(`<div class="cut"></div>`); cmp.appendChild(cut);
    cut.addEventListener('pointerdown', e => { e.stopPropagation(); cut.setPointerCapture(e.pointerId); const mv = ev => { const r = cmp.getBoundingClientRect(); const t = clamp((ev.clientX - r.left) / r.width, .05, .95); cut.style.left = t * 100 + '%'; clip.style.clipPath = `inset(0 ${100 - t * 100}% 0 0)`; }; cut.addEventListener('pointermove', mv); cut.addEventListener('pointerup', () => cut.removeEventListener('pointermove', mv), { once: true }); });
    el.querySelector('[data-s1]').appendChild(seg(['video', 'picture'], 'video', () => { }));
    el.querySelector('[data-s2]').appendChild(seg(['HEVC', 'H.264'], 'HEVC', () => { }));
    el.querySelector('[data-s3]').appendChild(seg(['source', '2K', '4K'], '4K', () => { }));
    el.querySelector('[data-s5]').appendChild(seg(['CBR', 'VBR', 'constant mass'], 'VBR', () => { }));
    // bitrate: free number + slider, any value
    const rate = h(`<span class="ratebox"><input class="field mono" id="exp-rate-${app.st.uid}" aria-label="Bit rate" value="45"><span class="faint">Mbps</span></span>`);
    const rs = VY.slider(45, 1, 400, 1, v => rate.querySelector('input').value = v); rs.style.width = '110px'; rate.prepend(rs);
    rate.querySelector('input').onchange = e => { const v = Math.max(1, Math.min(2000, +e.target.value || 45)); e.target.value = v; rs.set(Math.min(400, v)); };
    el.querySelector('[data-rate]').appendChild(rate);
    // export uses a saved preset (list or node), nothing else
    const pinfo = el.querySelector('[data-pinfo]');
    const showPreset = id => { const p = R.presets.find(x => x.id === id); pinfo.innerHTML = `<span class="tag${p.kind === 'node' ? ' exp' : ''}">${p.kind === 'node' ? 'Node preset' : 'List preset'}</span><span>${p.note}</span>`; };
    const opts = [{ head: 'List presets' }, ...R.presets.filter(p => p.kind === 'list').map(p => ({ label: p.name, note: p.note, id: p.id })), { head: 'Node preset' }, ...R.presets.filter(p => p.kind === 'node').map(p => ({ label: p.name, note: p.note, id: p.id })), { sep: true }, { label: 'Save current settings as preset...', id: '__save' }];
    el.querySelector('[data-preset]').appendChild(app.select('Export the used preset (save the preset in professional mode first)', opts, 'extreme', (v, o) => { if (o.id === '__save') return app.dialog('savePresetList'); showPreset(o.id); }, 170));
    showPreset('max');
    const trimCv = el.querySelector('.trimrail canvas');
    const btn = el.querySelector('[data-start]'), bar = el.querySelector('.big-prog u'), pct = el.querySelector('[data-pct]'); let tm;
    btn.onclick = () => {
      if (tm) { clearInterval(tm); tm = null; btn.innerHTML = `${I('upload')} continue exporting`; btn.classList.add('primary'); return; }
      btn.classList.remove('primary'); btn.innerHTML = `${I('pause')}Pause`; let p = parseFloat(bar.style.width) || 0;
      tm = setInterval(() => { p = Math.min(100, p + .6); bar.style.width = p + '%'; pct.textContent = p.toFixed(1) + '%'; const u = q.querySelector('.qitem.sel .qprog u'); if (u) u.style.width = p + '%'; if (p >= 100) { clearInterval(tm); tm = null; btn.innerHTML = `${I('check')} completed`; } }, 60);
    };
    return { el, onShow() { requestAnimationFrame(() => { const w = trimCv.clientWidth, hh = trimCv.clientHeight; trimCv.width = w * 2; trimCv.height = hh * 2; const g = trimCv.getContext('2d'); g.scale(2, 2); for (let i = 0; i < w; i += 36) { const c = document.createElement('canvas'); c.style.width = '36px'; c.style.height = hh + 'px'; } const grd = g.createLinearGradient(0, 0, w, 0);['#35295A', '#E8784A', '#0B2B3A', '#5B2F5E', '#2C6F7A', '#D8577A'].forEach((c, i, arr) => grd.addColorStop(i / (arr.length - 1), c)); g.fillStyle = grd; g.fillRect(0, 0, w, hh); for (let x = 0; x < w; x += 36) { g.fillStyle = 'rgba(0,0,0,.35)'; g.fillRect(x, 0, 1, hh); } }); } };
  };

  // ======================= Settings =======================
  PAGES.set = app => {
    const st = app.st;
    const el = h(`<section class="set" aria-label="Setting">
      <nav class="card setnav" data-in style="--d:0"><span class="h2">Setting</span></nav>
      <div class="card setbody" data-in style="--d:1"></div></section>`);
    const nav = el.querySelector('.setnav'), body = el.querySelector('.setbody');
    const SECS = [['look', 'home', 'General and appearance'], ['play', 'play', 'play'], ['ps5', 'gamepad', 'PS5 streaming'], ['keys', 'zap', 'shortcut key'], ['comp', 'box', 'Components and Licensing'], ['about', 'info', 'about']];
    let cur = 'look';
    SECS.forEach(([id, ic, n]) => { const b = h(`<button role="tab" data-s="${id}">${I(ic)}${n}</button>`); b.onclick = () => { cur = id; render(true); }; nav.appendChild(b); });
    const row = (lab, sub, ctl) => { const r = h(`<div class="row"><span class="lab">${lab}${sub ? `<small>${sub}</small>` : ''}</span></div>`); if (ctl) r.appendChild(typeof ctl === 'string' ? h(ctl) : ctl); return r; };
    function render(anim) {
      nav.querySelectorAll('button').forEach(b => b.setAttribute('aria-selected', b.dataset.s === cur));
      body.innerHTML = ''; const s = h(`<section></section>`); body.appendChild(s);
      if (cur === 'look') {
        s.append(h(`<div class="h1">General and appearance</div>`), h(`<p class="lead">The interface can be adjusted at any time without affecting playback and enhanced settings.</p>`));
        const g = h(`<div class="sgroup"></div>`);
        g.appendChild(row('Page switching bar', 'Normally hidden; pops down when the mouse hits the top of the window', seg(['auto-hide', 'always show'], st.dockPinned ? 'always show' : 'auto-hide', v => app.setDockPinned(v === 'always show'))));
        const sws = h(`<div style="display:flex;gap:10px"></div>`);
        [['orange', '#FF8A3D'], ['white', '#F3F3F5']].forEach(([id, c]) => { const b = h(`<button type="button" class="swatch" title="${id === 'orange' ? 'Orange' : 'White halo'}" style="background:${c}" aria-pressed="${st.accent === id}"></button>`); b.onclick = () => { sws.querySelectorAll('.swatch').forEach(x => x.setAttribute('aria-pressed', x === b)); app.setAccent(id); }; sws.appendChild(b); });
        g.appendChild(row('accent color', 'Switch, progress, selected state', sws));
        g.appendChild(row('Reduce animation', 'Turn off elasticity and transitions, and the UI will remain static during playback', sw(st.reduced, v => app.setReduced(v))));
        g.appendChild(row('Background gradient intensity', 'Very light gradient and jitter (anti-color banding) on a dark base', seg(['none', 'light', 'Medium'], 'light', () => { })));
        g.appendChild(row('Interface scaling', 'Follow Windows display scaling', seg(['automatic', '100%', '125%', '150%'], 'automatic', () => { })));
        s.appendChild(g);
        const g2 = h(`<div class="sgroup"></div>`);
        g2.appendChild(row('Default page when opening', 'Home page = the page where you select the film source (you can also return here by clicking on the logo at the top)', seg(['front page', 'minimalist mode', 'Professional mode', 'last time'], 'front page', () => app.applyChange(false))));
                g2.appendChild(row('interface language', '', '<button class="select"><span>Simplified Chinese</span>' + I('down') + '</button>'));
        s.appendChild(g2);
      } else if (cur === 'play') {
        s.append(h(`<div class="h1">play</div>`), h(`<p class="lead">Default behavior for file playback and subtitles.</p>`));
        const g = h(`<div class="sgroup"></div>`);
        g.appendChild(row('decoding', 'Automatically give priority to hardware decoding, and fall back to software decoding if it fails.', seg(['automatic', 'hardware decoding', 'software decoding'], 'automatic', () => { })));
        g.appendChild(row('Remember play position', '', sw(true, () => { })));
        g.appendChild(row('Subtitle default font size', 'Double lines are not automatically reduced', seg(['Small', 'Medium', 'big'], 'Medium', () => { })));
        g.appendChild(row('Screenshot save location', 'SDR saves PNG, HDR saves JPEG XR', '<button class="select"><span>Pictures\\Veyra Screenshots</span>' + I('folder') + '</button>'));
        s.appendChild(g);
      } else if (cur === 'cap') {
        s.append(h(`<div class="h1">capture card</div>`), h(`<p class="lead">This is the default value, the current connection is adjusted in the source panel.</p>`));
        const g = h(`<div class="sgroup"></div>`);
        g.appendChild(row('Default device', '', '<button class="select"><span>Elgato 4K60 Pro MK.2</span>' + I('down') + '</button>'));
        g.appendChild(row('Pixel format first', '', seg(['YUY2', 'NV12', 'RGB24'], 'YUY2', () => { })));
        g.appendChild(row('Enter color', '', seg(['automatic', 'BT.709', 'BT.2020'], 'automatic', () => { })));
        g.appendChild(row('audio monitoring', 'Only connect explicitly selected inputs', '<button class="select"><span>[WASAPI] capture card audio</span>' + I('down') + '</button>'));
        g.appendChild(row('Automatically continue the last capture after startup', '', sw(false, () => { })));
        s.appendChild(g);
      } else if (cur === 'ps5') {
        s.append(h(`<div class="h1">PS5 streaming</div>`), h(`<p class="lead">Console and PSN credentials are stored encrypted in %LOCALAPPDATA%\\Veyra\\remoteplay. </p>`));
        const g = h(`<div class="sgroup"></div>`);
        g.appendChild(row('Host saved', 'PS5-8F21 · 192.168.1.42', '<button class="btn">manage</button>'));
        g.appendChild(row('coding', '', seg(['H.264', 'H.265'], 'H.265', () => { })));
        g.appendChild(row('Request code rate', 'The host does not guarantee that the', '<span class="val" style="min-width:70px">40 Mbps</span>'));
        g.appendChild(row('PSN account', 'Logged in', '<button class="btn ghost">quit</button>'));
        s.appendChild(g);
      } else if (cur === 'keys') {
        s.append(h(`<div class="h1">shortcut key</div>`), h(`<p class="lead">Click the button on the right to rebind.</p>`));
        const g = h(`<div class="sgroup"></div>`);
        [['play/pause', 'Space'], ['full screen', 'F'], ['Lock full screen control bar', 'Ctrl + L'], ['Press and hold to view original painting', 'V'], ['screenshot', 'Ctrl + S'], ['Switch minimalist / professional', 'Tab']].forEach(([a, k]) => g.appendChild(row(a, '', `<span class="tag mono" style="height:26px;padding:0 10px">${k}</span>`)));
        s.appendChild(g);
      } else if (cur === 'comp') {
        s.append(h(`<div class="h1">Components and Licensing</div>`), h(`<p class="lead">The running components are all experimental runtimes and are not officially partnered or certified by NVIDIA. See release-runtime-manifest.json for detailed hashes.</p>`));
        const g = h(`<div class="sgroup comp-list"></div>`);
        [['nvngx_dlssnr.dll', 'NVIDIA original · 310.8.0.0 · Signature valid', 'ok'], ['nvngx_dlssnr.dll (Community)', '310.8.0.0 · HashMismatch · Community modified version', 'exp'], ['nvngx_truehdr.dll', 'RTX Video SDK 1.1.0 · Signature is valid', 'ok'], ['FFmpeg (PS5 slice patch)', 'n9.0.1 · LGPL · Attached is the corresponding source code', 'ok'], ['Qt 6', 'LGPLv3 · Dynamic link', 'ok']].forEach(([n, d, k]) => g.appendChild(row(n, d, `<span class="tag ${k === 'exp' ? 'exp' : ''}">${k === 'exp' ? 'Experiment' : 'Loaded'}</span>`)));
        s.appendChild(g);
      } else {
        s.append(h(`<div style="display:flex;align-items:center;gap:18px;margin-bottom:20px"><img src="logo.png" alt="" style="width:88px;filter:drop-shadow(0 0 14px rgba(255,255,255,.4))"><div><div class="h1">Veyra</div><div class="muted">Interface prototype · Based on 1.4.4 functionality</div></div></div>`));
        const g = h(`<div class="sgroup"></div>`);
        g.appendChild(row('Check for updates', 'GitHub · Likely7/Veyra-NRVideo', '<button class="btn">examine</button>'));
        g.appendChild(row('Feedback question', 'Comes with diagnostic information', '<button class="btn">Open</button>'));
        g.appendChild(row('Communication groups and sponsorship', '', '<button class="btn">View QR code</button>'));
        s.appendChild(g);
      }
      s.querySelectorAll('.seg').forEach(x => requestAnimationFrame(() => x._sync(true)));
      if (anim) [...s.children].forEach((x, i) => x.animate([{ opacity: 0, transform: 'translateY(12px)' }, { opacity: 1, transform: 'none' }], { duration: 480, delay: i * 40, easing: 'cubic-bezier(.22,1.25,.36,1)', fill: 'backwards' }));
    }
    return { el, onShow() { render(false); } };
  };
})();
