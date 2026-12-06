// Dialogs: capture card / PS5 streaming / screen capture / subtitle settings / audio settings - fields follow the current Win32 panels.
(function () {
  const { h, I, seg, sw, slider, scene, DIALOGS } = window.VY;

  DIALOGS.capture = app => {
    const b = h(`<div></div>`);
    const prev = h(`<div class="cap-prev"><div class="video"></div><div class="cap-meta"><span class="tag ok">The signal is normal</span><span class="mono">1920×1080 · 59.94 fps · YUY2</span></div></div>`);
    prev.querySelector('.video').appendChild(scene(21, 1));
    b.appendChild(prev);
    const devRow = app.row('video input device', '', app.select('video input device', ['Elgato 4K60 Pro MK.2', 'USB3.0 HD Video Capture', 'OBS Virtual Camera'], 'Elgato 4K60 Pro MK.2', null, 230), h(`<button class="btn ghost icon" title="Refresh device">${I('refresh')}</button>`));
    b.append(app.sec('equipment'), app.group(devRow));
    b.append(app.sec('Format (valid after reconnection)'), app.group(
      app.row('The formats actually supported by the device', 'Reported by device', app.select('Format', ['1080p · 60 fps · YUY2', '1080p · 60 fps · NV12', '1080p · 30 fps · YUY2', '2160p · 30 fps · NV12', '2160p · 60 fps · P010'], '1080p · 60 fps · YUY2', null, 230)),
      app.row('Input color space', '', app.select('color', ['Automatic · Device Metadata', 'Rec.709 · SDR', 'Rec.2100 PQ · HDR10', 'Rec.2100 HLG'], 'Automatic · Device Metadata', null, 200)),
      app.row('Color range', '', seg(['automatic', 'Limited / Limited', 'Complete / Full'], 'automatic', () => { })),
      app.row('device buffer', 'Changes require reconnection', seg(['automatic', 'Minimum 1 frame', 'Driver default'], 'automatic', () => { })),
      app.row('Convert to SDR display', 'After receiving HDR, also press SDR preview, effective immediately', sw(false, () => { })),
      app.row('flip the screen up and down', 'Capture Check when the screen is inverted, it will take effect immediately', sw(false, () => { }))
    ));
    b.append(app.sec('Audio'), app.group(
      app.row('audio monitoring', 'Only connects to explicitly selected inputs, does not automatically switch to microphone', app.select('Audio', [{ head: 'DirectShow' }, { label: '[DirectShow] Elgato 4K60 Pro MK.2 Audio' }, { head: 'WASAPI' }, { label: '[WASAPI] capture card audio (Elgato)' }, { label: '[WASAPI] Microphone Array' }, { sep: true }, { label: 'Do not monitor audio' }], '[WASAPI] capture card audio (Elgato)', null, 260)),
      app.row('Try video device built-in audio', '', sw(false, () => { })),
      app.row('Dolby/DTS bitstream', '', app.select('Bit stream', ['Auto: Prioritize PCM', 'Forced linear PCM', 'Bit stream priority: pass through to the power amplifier'], 'Auto: Prioritize PCM', null, 180))
    ));
    b.append(app.sec('Rhythm'), app.group(
      app.row('Limit input frame rate', 'Directly request the capture card to send frames at this frame rate; 0 = follow the selected format, support decimals, and need to reconnect', h(`<span class="ratebox"><input class="field mono" id="cap-fps-${app.st.uid}" aria-label="Limit input frame rate" value="0" style="width:84px;text-align:right"><span class="faint">FPS</span></span>`)),
      app.row('60Hz input is processed at 30fps', 'Turn on when the console game outputs 30 frames and the capture card outputs 60 frames.', sw(false, () => { }))));

    return { icon: 'video', title: 'capture card', sub: 'After connecting the device, first close the enhanced confirmation basic screen, and then open it as needed.', body: b, foot: 'Close other software occupying the same capture card', width: 620, actions: [{ label: 'Cancel' }, { label: 'Connect and start', primary: true, icon: 'play', run: () => app.go('min') }] };
  };

  DIALOGS.ps5 = app => {
    const b = h(`<div></div>`);
    const host = h(`<div class="hostcard"><span class="hico">${I('gamepad')}</span><div class="t"><b>PS5-8F21</b><small>192.168.1.42 · Paired · Standby</small></div><span class="tag ok">saved</span><button class="btn">${I('zap')} wake up</button><button class="btn ghost icon" title="Delete pairing">${I('trash')}</button></div>`);
    const find = h(`<button class="btn" style="width:100%;justify-content:center;margin-top:8px">${I('search')}Find LAN host</button>`);
    find.onclick = () => { find.innerHTML = `<span class="spin"></span>Looking for... Cancel anytime`; setTimeout(() => find.innerHTML = `${I('search')} found 1 unit · Search again`, 1600); };
    b.append(app.sec('Host'), host, find);
    b.append(app.row('Fill in address manually', 'PS5 Settings → Network → Connection Status → View connection status', h(`<input class="field" id="ps5-ip-${app.st.uid}" placeholder="192.168.1.x" style="width:170px">`)));
    b.append(app.sec('Accounts and Matching'), app.group(
      app.row('PSN Account ID', 'Not a nickname or Online ID', h(`<input class="field mono" id="ps5-acc-${app.st.uid}" value="bG9yZW0taXBzdW0=" style="width:190px">`), h(`<button class="btn">${I('globe')}Login to PSN</button>`)),
      app.row('8-digit pairing code', 'First pairing required: PS5 Remote Play → Linked Device', h(`<input class="field mono" id="ps5-pin-${app.st.uid}" placeholder="••••••••" maxlength="8" style="width:140px;letter-spacing:.2em">`)),
      app.row('Login PIN (optional)', '', h(`<input class="field mono" id="ps5-lpin-${app.st.uid}" placeholder="number" style="width:140px">`))
    ));
    b.append(app.sec('streaming image quality'), app.group(
      app.row('input resolution', 'Console native streaming up to 1080p', seg(['720p · 60', '1080p · 30', '1080p · 60'], '1080p · 60', () => { })),
      app.row('coding', '', seg(['H.264 · SDR', 'H.265 · SDR', 'H.265 · HDR (Experimental)'], 'H.265 · SDR', () => { })),
      app.sliderRow('Code rate request', 40, 5, 100, 1, ' Mbps', { sub: 'The host does not guarantee that the requested value will be met', w: 150 }),
      app.row('decoding', '', seg(['Automatic · Prioritize hardware decoding', 'D3D12VA hardware', 'CPU software'], 'Automatic · Prioritize hardware decoding', () => { }))
    ));
    b.append(app.sec('handle'), app.group(app.row('DualSense forwarding', 'USB first; "View Only" does not forward handles', seg(['Forward', 'watch only'], 'Forward', () => { })), app.row('Calibrate gyroscope', '', h(`<button class="btn">calibration</button>`))));
    return { icon: 'gamepad', title: 'PS5 streaming', sub: 'LAN Remote Play · Credentials are encrypted and saved locally', body: b, foot: 'External network streaming has not yet been implemented', width: 640, actions: [{ label: 'Cancel' }, { label: 'connect', primary: true, icon: 'play', run: () => app.go('min') }] };
  };

  DIALOGS.screen = app => {
    const b = h(`<div></div>`);
    const kind = seg(['window', 'monitor'], 'window', v => render(v));
    const grid = h(`<div class="targets"></div>`);
    const W = [['Cyberpunk 2077', 'Cyberpunk2077.exe', 1, 0], ['OBS Studio 31.0', 'obs64.exe', 2, 1], ['Bilibili Live', 'livehime.exe', 3, 2], ['Microsoft Edge', 'msedge.exe', 4, 1], ['Steam', 'steam.exe', 5, 0], ['Veyra subtitle debugging', 'notepad.exe', 6, 2]];
    const M = [['Monitor 1 · Home screen', '3840×2160 · 144Hz · HDR', 7, 0], ['Monitor 2', '2560×1440 · 165Hz', 8, 1]];
    function render(v) {
      grid.innerHTML = '';
      (v === 'window' ? W : M).forEach(([t, s, seed, pal], i) => {
        const c = h(`<button class="target${i === 0 ? ' sel' : ''}"><div class="thumb"></div><b>${t}</b><small>${s}</small></button>`);
        c.querySelector('.thumb').appendChild(scene(seed, pal));
        c.onclick = () => { grid.querySelectorAll('.target').forEach(x => x.classList.toggle('sel', x === c)); };
        grid.appendChild(c);
      });
      grid.style.gridTemplateColumns = v === 'window' ? 'repeat(3,1fr)' : 'repeat(2,1fr)';
    }
    render('window');
    b.append(h(`<div style="display:flex;align-items:center;gap:10px;margin:6px 0 10px"></div>`));
    b.firstChild.append(kind, h(`<span class="sp" style="flex:1"></span>`), h(`<button class="btn ghost">${I('refresh')} refresh</button>`));
    b.appendChild(grid);
    b.append(app.sec('Options'), app.group(
      app.row('Capture mode', '', seg(['Windows Graphics Capture', 'DXGI display compatible (no pointers)'], 'Windows Graphics Capture', () => { })),
      app.row('Frame rate cap', '', seg(['30', '60', '120', '144', '240'], '60', () => { })),
      app.row('Show mouse pointer', '', sw(true, () => { })),
      app.row('Crop/pixel', 'Up · Down · Left · Right', h(`<span style="display:flex;gap:6px">${['upper', 'lower', 'left', 'right'].map(x => `<input class="field mono" id="crop-${x}-${app.st.uid}" aria-label="Crop ${x}" value="0" style="width:52px">`).join('')}</span>`)),
      app.row('fill window', '', sw(false, () => { }))
    ));
    return { icon: 'monitor', title: 'screen capture', sub: 'Use a window or the entire monitor as the source', body: b, width: 700, actions: [{ label: 'Cancel' }, { label: 'Start capturing', primary: true, icon: 'play', run: () => app.go('min') }] };
  };

  DIALOGS.subtitle = app => {
    const b = h(`<div></div>`);
    const pv = h(`<div class="sub-prev"><div class="video"></div><div class="subline"><span>Where we are going,</span><span>There are no markers on the map.</span></div></div>`);
    pv.querySelector('.video').appendChild(scene(31, 2));
    const line = pv.querySelector('.subline');
    const setSize = v => line.style.fontSize = (v * .42) + 'px';
    b.appendChild(pv);
    b.append(app.sec('subtitle track'), app.group(
      app.row('main subtitles', '', app.select('main subtitles', ['closure', 'Simplified Chinese · Embedded ASS', 'English · Embedded SRT', 'External: Dune.zh.srt'], 'Simplified Chinese · Embedded ASS', null, 220), h(`<button class="btn ghost">${I('import')}Load</button>`)),
      app.row('Main subtitle delay', '', h(`<span class="stepper"><button class="btn icon">${I('minus')}</button><input class="field mono" id="sub-delay-${app.st.uid}" value="0 ms" style="width:76px;text-align:center"><button class="btn icon">${I('plus')}</button></span>`))
    ));
    const size = h(`<span class="val">48</span>`), sz = slider(48, 20, 96, 1, v => { size.textContent = v; setSize(v); }); sz.style.width = '170px';
    const bottom = h(`<span class="val">6%</span>`), bt = slider(6, 0, 30, 1, v => { bottom.textContent = v + '%'; line.style.bottom = (v + 2) + '%'; }); bt.style.width = '170px';
    b.append(app.sec('Appearance'), app.group(
      app.row('font', '', app.select('font', ['Original subtitle font', 'Noto Sans SC', 'DengXian', 'SimHei', 'Segoe UI'], 'Original subtitle font', v => line.style.fontFamily = v === 'Original subtitle font' ? '' : `"${v}",sans-serif`, 180)),
      app.row('Font size', 'Double lines are not automatically reduced', sz, size),
      app.row('Stroke', '', seg(['none', 'thin', 'Medium', 'thick'], 'Medium', v => line.dataset.stroke = v)),
      app.row('background strip', '', sw(false, v => line.classList.toggle('bar', v))),
      app.row('bottom distance', '', bt, bottom),
      app.row('Automatically reduce font size to fit target number of lines', '', sw(false, () => { }))
    ));
    requestAnimationFrame(() => setSize(48));
    return { icon: 'type', title: 'Subtitle settings', sub: 'Real-time preview, settings take effect on all files', body: b, width: 620, actions: [{ label: 'Restore default' }, { label: 'Finish', primary: true }] };
  };

  DIALOGS.audio = app => {
    const b = h(`<div></div>`);
    const tracks = h(`<div class="tracks"></div>`);
    [['TrueHD 7.1', 'English · 48 kHz', true], ['AC-3 5.1', 'Mandarin · 48 kHz', false], ['AAC 2.0', 'Director\'s Commentary · 48 kHz', false]].forEach(([t, s, on]) => {
      const r = h(`<button class="trk${on ? ' sel' : ''}"><span class="bars"><i></i><i></i><i></i><i></i></span><span><b>${t}</b><small>${s}</small></span><span class="chk">${I('check')}</span></button>`);
      r.onclick = () => tracks.querySelectorAll('.trk').forEach(x => x.classList.toggle('sel', x === r)); tracks.appendChild(r);
    });
    b.append(app.sec('audio track'), tracks);
    b.append(app.sec('output'), app.group(
      app.row('output device', '', app.select('output device', ['Follow system default', 'Speaker (Realtek)', 'HDMI · LG OLED', 'Headphones (DualSense)'], 'Follow system default', null, 200)),
      app.sliderRow('volume', 70, 0, 100, 1, '%', { w: 170 }),
      app.row('multi-channel', '5.1 / 7.1 Output according to device capabilities', seg(['automatic', 'stereo downmix'], 'automatic', () => { }))
    ));
    b.append(app.sec('audio/video sync'), app.group(
      app.row('sync mode', '', seg(['automatic', 'Manual'], 'automatic', () => { })),
      app.sliderRow('Manual offset', 0, -500, 500, 10, ' ms', { w: 170, center: true, sub: 'Negative value = sound advanced' }),
      app.row('current deviation', 'Measured within the software, not the actual measurement of the speaker', h(`<span class="val">+12 ms</span>`))
    ));
    return { icon: 'music', title: 'audio settings', body: b, width: 560, actions: [{ label: 'Finish', primary: true }] };
  };
})();
