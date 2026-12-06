// Pages: home (home) and minimalist (min)
(function () {
  const { h, I, R, scene, slider, PAGES } = window.VY;

  // ======================= Home (click Logo to return here) =======================
  PAGES.home = app => {
    const el = h(`<section class="home" aria-label="front page">
      <img class="mark" src="logo.png" alt="" data-in>
      <div class="hello" data-in style="--d:1"><div class="h1">What to watch today?</div><div class="muted">Select a video source to start. Image quality presets and frame generation can be switched at any time in the playback bar.</div></div>
      <div class="srcgrid">
        <button class="srccard" data-in style="--d:2" data-src="file"><span class="ico">${I('folder')}</span><span><b>Open video</b><small>MP4 · MKV · Pictures</small></span></button>
        <button class="srccard" data-in style="--d:3" data-dlg="capture"><span class="ico">${I('video')}</span><span><b>capture card</b><small>Elgato 4K60 Pro MK.2</small></span></button>
        <button class="srccard" data-in style="--d:4" data-dlg="ps5"><span class="ico">${I('gamepad')}</span><span><b>PS5 streaming</b><small>1 host saved</small></span></button>
        <button class="srccard" data-in style="--d:5" data-dlg="screen"><span class="ico">${I('monitor')}</span><span><b>screen capture</b><small>window or monitor</small></span></button>
      </div>
      <div class="resume" data-in style="--d:6"><span class="rico">${I('gamepad')}</span>
        <div class="t"><b>Continue the last game</b><small>Elgato 4K60 Pro MK.2 · 1080p60 · YUY2 · Default "Ultimate"</small></div><button class="btn primary" data-resume>${I('play')}Start</button></div>
      <div class="recent" data-in style="--d:7"><span class="faint">recent</span><span class="chip" data-src="file">${I('film')}Dune.Part.Two.2160p.mkv</span><span class="chip" data-src="file">${I('film')}Cyberpunk Record_0918.mp4</span><span class="chip">${I('image')}Screenshot_night scene.png</span></div>
    </section>`);
    el.querySelectorAll('[data-src],[data-resume]').forEach(b => b.onclick = () => app.go('min'));
    el.querySelectorAll('[data-dlg]').forEach(b => b.onclick = () => app.dialog(b.dataset.dlg));
    return { el };
  };

  // ======================= Minimalist =======================
  // The window snaps to the film's aspect ratio (no letterbox bars); a large rounded control pill
  // straddles the bottom edge of the picture. Pure black when nothing is loaded.
  PAGES.min = app => {
    const st = app.st;
    const el = h(`<section class="min" aria-label="minimalist mode">
      <div class="stage"><div class="screen"><div class="video"></div></div></div>
      <div class="cine-bar">
        <div class="cb-left"><span class="art"></span><span class="meta"><b>Dune: Part 2</b><small>Dune.Part.Two.2160p.mkv</small></span></div>
        <div class="cb-mid">
          <div class="cb-btns">
            <button class="cbtn" data-cc title="subtitle">${I('cc')}</button>
            <button class="cbtn" title="Go back 10 seconds"><svg class="i" viewBox="0 0 24 24"><path d="M11 17l-5-5 5-5"/><path d="M18 17l-5-5 5-5"/></svg></button>
            <button class="play" data-state="pause" aria-label="play/pause"><svg viewBox="0 0 24 24" class="pi pi-play"><polygon points="7 4 20 12 7 20"/></svg><svg viewBox="0 0 24 24" class="pi pi-pause"><rect x="6" y="4" width="4.5" height="16" rx="1.2"/><rect x="13.5" y="4" width="4.5" height="16" rx="1.2"/></svg></button>
            <button class="cbtn" title="Go forward 10 seconds"><svg class="i" viewBox="0 0 24 24"><path d="M13 17l5-5-5-5"/><path d="M6 17l5-5-5-5"/></svg></button>
            <button class="cbtn" data-audio title="audio track">${I('music')}</button>
          </div>
          <div class="seekrow"><span>1:12:40</span><div class="seek"><div class="rail"><div class="buf"></div><div class="played"></div></div><div class="thumb"></div><div class="peek"><span>1:12:40</span></div></div><span>2:46:10</span></div>
        </div>
        <div class="cb-right">
          <button class="pill" data-preset><span class="dot"></span><b data-pv></b></button>
          <div class="vol">${I('vol')}</div>
          <button class="cbtn" title="full screen">${I('max')}</button>
        </div>
      </div>
    </section>`);
    el.querySelector('.video').appendChild(scene(7, 0));
    el.querySelector('.art').appendChild(scene(7, 0));
    el.querySelector('.peek').prepend(scene(11, 2));
    el.querySelector('.vol').appendChild(slider(.7, 0, 1, .01, () => { }));
    const play = el.querySelector('.play'); play.onclick = () => play.dataset.state = play.dataset.state === 'pause' ? 'play' : 'pause';
    const pv = el.querySelector('[data-pv]');
    const sync = () => {
      pv.textContent = R.presets.find(p => p.id === st.preset)?.name || 'Customize';
      const [k, t] = st.status; const d = el.querySelector('.pill .dot'); d.className = 'dot' + (k === 'ok' ? '' : ' ' + k); d.title = t;
    };
    const presetMenu = (anchor) => app.menu(anchor, 'Default', [
      { head: 'List presets' }, ...R.presets.filter(p => p.kind === 'list').map(p => ({ label: p.name, note: p.note, id: p.id, checked: p.id === st.preset })),
      { head: 'Node preset' }, ...R.presets.filter(p => p.kind === 'node').map(p => ({ label: p.name, note: p.note, id: p.id, checked: p.id === st.preset, tag: '<span class="tag">node</span>' })),
      { sep: true }, { label: 'Go to professional mode to manage presets...', icon: 'sliders', id: '__pro' }
    ], o => { if (o.id === '__pro') return app.go('pro'); st.preset = o.id; app.applyChange(true); sync(); });
    el.querySelector('[data-preset]').onclick = e => presetMenu(e.currentTarget);
    el.querySelector('[data-cc]').onclick = e => app.menu(e.currentTarget, 'subtitle', [{ label: 'closure' }, { label: 'Simplified Chinese · Embedded ASS', checked: true }, { label: 'English · Embedded SRT' }, { label: 'Loading external subtitles...', icon: 'import' }, { sep: true }, { label: 'Subtitle settings...', note: 'Font, font size, stroke, position, delay', icon: 'type', act: 'dlg' }], o => { if (o.act) app.dialog('subtitle'); });
    el.querySelector('[data-audio]').onclick = e => app.menu(e.currentTarget, 'audio track', [{ label: 'TrueHD 7.1 · English', checked: true }, { label: 'AC-3 5.1 · Mandarin' }, { label: 'AAC 2.0 · Director\'s Commentary' }, { sep: true }, { label: 'Audio settings...', note: 'Output devices, audio/video sync, offset', icon: 'music', act: 'dlg' }], o => { if (o.act) app.dialog('audio'); });
    // aspect: the whole window snaps to the film (default 2.39:1). Height = picture + the lower half of the control pill.
    const BAR_BELOW = 46;
    const fitAspect = () => {
      const ar = st.aspect || 2.39, W = app.root.offsetWidth;
      app.root.style.height = Math.round(W / ar + BAR_BELOW) + 'px';
      el.style.setProperty('--pic-h', Math.round(W / ar) + 'px');
    };
    app.setAspect = ar => { st.aspect = ar; if (el.classList.contains('on')) fitAspect(); };
    app.on(k => { if (k === 'status' && el.classList.contains('on')) sync(); });
    return {
      el, onShow() {
        sync();
        requestAnimationFrame(() => requestAnimationFrame(fitAspect));
      }
    };
  };
})();
