// Presets: Menu, Save As, Manage; and confirmation for switching to node mode. List presets are kept completely separate from node presets.
(function () {
  const { h, I, R, seg, sw, DIALOGS } = window.VY;
  const KIND = { list: 'list', node: 'node' };

  VY.presetMenu = (app, anchor, kind) => {
    const st = app.st, mine = R.presets.filter(p => p.kind === kind);
    app.menu(anchor, `${KIND[kind]}Default`, [
      ...mine.map(p => ({ label: p.name, note: p.note, id: p.id, checked: p.id === (kind === 'node' ? st.nodePreset : st.preset), tag: p.builtin ? '<span class="tag">built-in</span>' : '' })),
      { sep: true },
      { label: 'Save current settings as preset...', icon: 'plus', act: 'save' },
      { label: 'Manage presets...', note: 'Rename · Delete · Set as startup default', icon: 'settings', act: 'manage' }
    ], o => {
      if (o.act === 'save') return app.dialog(kind === 'node' ? 'savePresetNode' : 'savePresetList');
      if (o.act === 'manage') return app.dialog(kind === 'node' ? 'managePresetsNode' : 'managePresetsList');
      if (kind === 'node') st.nodePreset = o.id; else st.preset = o.id;
      app.applyChange(true); app.emit('preset');
    }, 'down');
  };

  // Summary of what the current configuration contains, so the user sees exactly what gets saved.
  function currentItems(app, kind) {
    if (kind === 'node') {
      const g = app.st.graph; if (!g) return [['link', 'Node mode has not been opened yet']];
      const names = g.chain.map(id => g.nodes.find(n => n.id === id)).map(n => [R.types[n.type].name, R.types[n.type].summary(n.p), n.on]);
      return [['Link order', g.chain.length + ' nodes, in order of canvas connections'], ...names];
    }
    return app.st.chain.map(n => [n.type === 'nr' ? 'NR layer ' + (app.st.chain.filter(x => x.type === 'nr').indexOf(n) + 1) : R.types[n.type].name, R.types[n.type].summary(n.p), n.on]);
  }

  function saveDialog(kind) {
    return app => {
      const b = h(`<div></div>`);
      const nameRow = h(`<div class="namebox"><label for="pn-${app.st.uid}-${kind}">Default name</label><input class="field" id="pn-${app.st.uid}-${kind}" value="${kind === 'node' ? 'My node chain 1' : 'My default 1'}"><small data-hint class="faint">The name will be displayed in the default menu in minimalist mode and export page</small></div>`);
      const inp = nameRow.querySelector('input'), hint = nameRow.querySelector('[data-hint]');
      inp.oninput = () => { const dup = R.presets.some(p => p.kind === kind && p.name === inp.value.trim()); hint.textContent = dup ? 'There is already a preset with the same name, saving it will overwrite it' : inp.value.trim() ? 'can be saved' : 'Please enter name'; hint.className = dup ? 'warn' : ''; };
      b.appendChild(nameRow);
      b.appendChild(app.sec(`What will be saved · The ${KIND[kind]} setting currently in use`));
      const list = h(`<div class="savelist"></div>`);
      currentItems(app, kind).forEach(([n, d, on]) => list.appendChild(h(`<div class="si${on === false ? ' off' : ''}"><span class="dot${on === false ? ' off' : ''}"></span><b>${n}</b><small>${d}</small>${on === false ? '<span class="tag">Closed</span>' : ''}</div>`)));
      b.appendChild(list);
      b.appendChild(app.sec('Options'));
      b.appendChild(app.group(
        app.row('Includes color correction', kind === 'node' ? 'All color correction nodes in the node will be saved together' : 'The list presets do not include color correction by default, so check them and save them together.', sw(kind === 'node', () => { })),
        app.row('Contains audio offset', '', sw(false, () => { })),
        app.row('Save and set as startup default', '', sw(false, () => { }))
      ));
      return { icon: 'plus', title: `Save as ${KIND[kind]} preset`, sub: `The ${KIND[kind]} preset and the ${kind === 'node' ? 'list' : 'node'} preset are saved separately and do not affect each other.`, body: b, width: 540,
        actions: [{ label: 'Cancel' }, { label: 'save preset', primary: true, icon: 'check', run: () => { R.presets.push({ id: 'u' + Date.now(), name: inp.value.trim() || 'Unnamed', note: 'Just saved', kind }); app.setStatus('ok', 'Preset saved'); } }] };
    };
  }
  DIALOGS.savePresetList = saveDialog('list');
  DIALOGS.savePresetNode = saveDialog('node');

  function manageDialog(kind0) {
    return app => {
      let kind = kind0;
      const b = h(`<div></div>`);
      const top = h(`<div style="display:flex;align-items:center;gap:10px;margin:4px 0 10px"></div>`);
      top.append(seg(['List presets', 'Node preset'], kind === 'node' ? 'Node preset' : 'List presets', v => { kind = v === 'Node preset' ? 'node' : 'list'; render(); }), h(`<span style="flex:1"></span>`), h(`<button class="btn ghost">${I('import')}import</button>`), h(`<button class="btn ghost">${I('upload')}export</button>`));
      const list = h(`<div class="plist"></div>`);
      b.append(top, list);
      let startDefault = { list: 'max', node: 'n-grade' };
      function render() {
        list.innerHTML = '';
        R.presets.filter(p => p.kind === kind).forEach(p => {
          const r = h(`<div class="prow"><span class="pico">${I(kind === 'node' ? 'nodes' : 'layers')}</span>
            <div class="pt"><input class="field pname" aria-label="Default name" ${p.builtin ? 'disabled' : ''}><small>${p.note}</small></div>
            ${startDefault[kind] === p.id ? '<span class="tag acc">Start default</span>' : ''}${p.builtin ? '<span class="tag">built-in</span>' : ''}
            <button class="btn ghost icon" data-def title="Set as startup default">${I('home')}</button>
            <button class="btn ghost icon" data-dup title="copy">${I('dup')}</button>
            <button class="btn ghost icon" data-del title="delete" ${p.builtin ? 'disabled' : ''}>${I('trash')}</button></div>`);
          r.querySelector('.pname').value = p.name;
          r.querySelector('.pname').onchange = e => p.name = e.target.value;
          r.querySelector('[data-def]').onclick = () => { startDefault[kind] = p.id; render(); };
          r.querySelector('[data-dup]').onclick = () => { R.presets.splice(R.presets.indexOf(p) + 1, 0, Object.assign({}, p, { id: 'c' + Date.now(), name: p.name + ' copy', builtin: false })); render(); };
          r.querySelector('[data-del]').onclick = () => { r.classList.add('bye'); setTimeout(() => { R.presets.splice(R.presets.indexOf(p), 1); render(); }, 240); };
          list.appendChild(r);
        });
        requestAnimationFrame(() => top.querySelector('.seg')._sync(true));
      }
      render();
      b.appendChild(h(`<p class="faint" style="font-size:11.5px;margin:10px 2px 0">Built-in presets cannot be deleted or renamed, but can be copied and modified. Both the export page and minimalist mode are chosen from the presets here.</p>`));
      return { icon: 'settings', title: 'Manage presets', body: b, width: 600, actions: [{ label: 'Finish', primary: true }] };
    };
  }
  DIALOGS.managePresetsList = manageDialog('list');
  DIALOGS.managePresetsNode = manageDialog('node');

  DIALOGS.toNode = app => {
    const b = h(`<div class="switchinfo">
      <div class="two"><div class="side"><span class="pico">${I('list')}</span><b>list mode</b><small>Fixed order: super resolution → NR → protection → HDR → frame generation</small><span class="tag">Current · settings will be retained as is</span></div>
      <span class="arrow">${I('right')}</span>
      <div class="side on"><span class="pico">${I('nodes')}</span><b>Node mode</b><small>Arrange nodes freely and run in order of connection</small><span class="tag acc">The last node chain: double color adjustment at the beginning and end</span></div></div>
      <ul><li>The settings and presets of the two modes are saved completely separately, and the original settings of the list are restored when switching back to the list.</li><li>Switching will re-establish the processing chain and the picture may freeze for hundreds of milliseconds.</li><li>Node mode is an experimental feature and free-arranged combinations have not been verified for image quality.</li></ul></div>`);
    return { icon: 'nodes', title: 'Switch to node mode?', body: b, width: 560, actions: [{ label: 'Cancel' }, { label: 'Switch to node mode', primary: true, icon: 'nodes', run: () => { app.st.proView = 'node'; app.applyChange(true); app.go('node'); } }] };
  };
  DIALOGS.toList = app => {
    const b = h(`<div class="switchinfo"><ul><li>Return to list mode to restore the previous settings and presets in the list.</li><li>The node chain will be retained and will be used next time you switch back to node mode.</li><li>Switching will re-establish the processing chain and the picture may freeze for hundreds of milliseconds.</li></ul></div>`);
    return { icon: 'list', title: 'Switch back to list mode?', body: b, width: 480, actions: [{ label: 'Cancel' }, { label: 'Switch to list mode', primary: true, icon: 'list', run: () => { app.st.proView = 'list'; app.applyChange(true); app.go('pro'); } }] };
  };
})();
