// Effect registry mock — mirrors current Veyra settings (EnhancementSettings / NrSettings / VideoHdrSettings / ColorSettings / FG).
// In the real build this comes from the C++ EffectRegistry (plan §6.1). `max` = how many instances a node graph may hold.
window.VY_REG = {
  categories: [
    { id: 'quality', name: 'image quality' },
    { id: 'color', name: 'color' },
    { id: 'hdr', name: 'HDR' },
    { id: 'motion', name: 'Frame generation' },
    { id: 'util', name: 'tool' }
  ],
  types: {
    sr: {
      name: 'super resolution resolution', cat: 'quality', icon: 'sparkles', hue: '#4F7BFF', max: 1,
      summary: p => `${p.algo} · ${p.target}${p.algo === 'RTX video super resolution ' ? ' · Quality ' + p.q: ''}`,
      params: [
        { k: 'algo', label: 'algorithm', type: 'select', opts: ['RTX video super resolution', 'DLSS super resolution', 'FSR 3.1 super resolution'], def: 'RTX video super resolution', rebuild: true },
        { k: 'target', label: 'target size', type: 'seg', opts: ['2K', '4K', '8K'], def: '4K', rebuild: true },
        { k: 'q', label: 'quality', type: 'seg', opts: ['1', '2', '3', '4'], def: '3', when: p => p.algo === 'RTX video super resolution' },
        { k: 'sharp', label: 'sharpness', type: 'slider', min: 0, max: 1, step: .01, def: .2, when: p => p.algo === 'DLSS super resolution' }
      ]
    },
    nr: {
      name: 'NR picture enhancement', cat: 'quality', icon: 'wand', hue: '#FF8A3D', exp: true, max: 4,
      summary: p => `${p.runtime} · Intensity ${(+p.intensity).toFixed(2)} · ${p.size}`,
      params: [
        { k: 'runtime', label: 'running version', type: 'select', opts: ['NVIDIA Original', 'Community Compatible Edition', 'RTX 30 compatible'], def: 'NVIDIA Original', rebuild: true },
        { k: 'size', label: 'Handling size', type: 'seg', opts: ['real time', 'Native'], def: 'real time', rebuild: true },
        { k: 'intensity', label: 'Model strength', type: 'slider', min: 0, max: 1, step: .01, def: 1 },
        { k: 'tone', label: 'local shading', type: 'slider', min: 0, max: 1, step: .01, def: 1, group: 'Model parameters' },
        { k: 'structure', label: 'local structure', type: 'slider', min: 0, max: 1, step: .01, def: 1, group: 'Model parameters' },
        { k: 'skin', label: 'Skin type · Unconfirmed', type: 'slider', min: -1, max: 1, step: .01, def: -1, group: 'Model parameters' },
        { k: 'style', label: 'Style·Experimentation', type: 'seg', opts: ['0', '1', '2'], def: '0', group: 'Model parameters' },
        { k: 'autoMask', label: 'Automask · Experiment', type: 'toggle', def: false, group: 'Model parameters' },
        { k: 'uiFix', label: 'UI fix · Not confirmed', type: 'toggle', def: false, group: 'Model parameters' },
        { k: 'total', label: 'total change intensity', type: 'slider', min: 0, max: 2, step: .01, def: 1, group: 'Enhanced variation' },
        { k: 'darken', label: 'Darkening changes', type: 'slider', min: 0, max: 2, step: .01, def: 1, group: 'Enhanced variation' },
        { k: 'brighten', label: 'Brightness changes', type: 'slider', min: 0, max: 2, step: .01, def: 1, group: 'Enhanced variation' },
        { k: 'rColor', label: 'color change', type: 'slider', min: 0, max: 2, step: .01, def: 1, group: 'Enhanced variation' },
        { k: 'rLuma', label: 'brightness change', type: 'slider', min: 0, max: 2, step: .01, def: 1, group: 'Enhanced variation' },
        { k: 'temporal', label: 'Time domain anti-flicker', type: 'toggle', def: false, group: 'experiment' },
        { k: 'lowLatency', label: 'Low latency mode (first NR then super resolution)', type: 'toggle', def: false, group: 'experiment', when: (p, idx) => true }
      ]
    },
    protect: {
      name: 'NR protected area', cat: 'util', icon: 'scan', hue: '#8A8A96', max: 1,
      summary: p => `${p.count} / 4 areas · Feather ${p.feather}px`,
      params: [
        { k: 'count', label: 'Selected area', type: 'readout', def: 1 },
        { k: 'feather', label: 'Feathering', type: 'slider', min: 0, max: 32, step: 1, def: 8 }
      ]
    },
    color: {
      name: 'Color grading', cat: 'color', icon: 'palette', hue: '#E0C341', max: 6,
      summary: p => `Exposure ${(+p.exposure).toFixed(2)} · Contrast ${Math.round(p.contrast)} · ${p.lut}`,
      params: [
        { k: 'exposure', label: 'Exposure (EV)', type: 'slider', min: -5, max: 5, step: .05, def: 0, center: true, group: 'Bright' },
        { k: 'contrast', label: 'Contrast', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'Bright' },
        { k: 'highlights', label: 'Highlights', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'Bright' },
        { k: 'shadows', label: 'shadow', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'Bright' },
        { k: 'whites', label: 'White', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'Bright' },
        { k: 'blacks', label: 'black', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'Bright' },
        { k: 'temperature', label: 'Color temperature (relative)', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'color', grad: 'linear-gradient(90deg,#4F8BFF,#ddd,#FFB547)' },
        { k: 'tint', label: 'tone', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'color', grad: 'linear-gradient(90deg,#4CD964,#ddd,#FF5AC8)' },
        { k: 'vibrance', label: 'Vibrance', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'color' },
        { k: 'saturation', label: 'saturation', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'color' },
        { k: 'curve', label: 'curve', type: 'curve', def: null, group: 'curve' },
        { k: 'mixer', label: 'Color mixer', type: 'mixer', def: null, group: 'Color mixer' },
        { k: 'grading', label: 'color grading', type: 'wheels', def: null, group: 'color grading' },
        { k: 'gBlend', label: 'mix', type: 'slider', min: 0, max: 100, step: 1, def: 50, group: 'color grading' },
        { k: 'gBalance', label: 'balance', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'color grading' },
        { k: 'calShadow', label: 'shadow tint', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'calibration' },
        { k: 'calRH', label: 'Red primary color · Hue', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'calibration' },
        { k: 'calRS', label: 'Red primary color · saturation', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'calibration' },
        { k: 'calGH', label: 'Green primary color · Hue', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'calibration' },
        { k: 'calGS', label: 'Green primary color · saturation', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'calibration' },
        { k: 'calBH', label: 'Blue primary color · Hue', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'calibration' },
        { k: 'calBS', label: 'Blue primary color · Saturation', type: 'slider', min: -100, max: 100, step: 1, def: 0, center: true, group: 'calibration' },
        { k: 'lut', label: '3D LUT', type: 'select', opts: ['Not using LUTs', 'Kodak 2383.cube', 'Teal & Orange.cube'], def: 'Not using LUTs', group: 'LUT' },
        { k: 'lutSpace', label: 'input space', type: 'seg', opts: ['Cineon', 'sRGB', 'PQ'], def: 'Cineon', group: 'LUT' },
        { k: 'lutStrength', label: 'LUT intensity', type: 'slider', min: 0, max: 100, step: 1, def: 100, group: 'LUT' }
      ]
    },
    vhdr: {
      name: 'RTX Video HDR', cat: 'hdr', icon: 'sun', hue: '#FFB547', max: 1, outHdr: true,
      summary: p => `Peak ${p.peak} nits · Medium gray ${p.mid}`,
      params: [
        { k: 'peak', label: 'peak brightness', type: 'slider', min: 400, max: 2000, step: 10, def: 1000 },
        { k: 'mid', label: 'middle gray', type: 'slider', min: 10, max: 100, step: 1, def: 50 },
        { k: 'contrast', label: 'contrast', type: 'slider', min: 0, max: 200, step: 1, def: 100 },
        { k: 'sat', label: 'saturation', type: 'slider', min: 0, max: 200, step: 1, def: 100 }
      ]
    },
    fg: {
      name: 'Frame generation', cat: 'motion', icon: 'layers', hue: '#3DDC84', max: 1, last: true,
      summary: p => `${p.method.replace(' frame generation', '').replace(' · experimental', '')} · ${p.mult}${p.strict? ' · strict rhythm' : ''} · upper limit ${p.cap === 'custom' ? p.capFps + ' fps' : p.cap}`,
      params: [
        { k: 'method', label: 'frame generation method', type: 'select', opts: ['DLSS frame generation', 'Intel XeSS · Experiment'], def: 'DLSS frame generation', rebuild: true },
        { k: 'mult', label: 'magnification', type: 'seg', opts: p => p.method === 'DLSS frame generation' ? ['2X', '3X', '4X', '6X'] : ['2X', '3X', '4X'], def: '2X', rebuild: true },
        { k: 'strict', label: 'Strict frame generation rhythm', type: 'toggle', def: false, sub: 'Frame synchronization · Off by default' },
        { k: 'flow', label: 'Optical flow source', type: 'select', opts: ['NVIDIA NVOF', 'AMD FidelityFX · Experiment', 'GPU DIS · FAST Experiment'], def: 'NVIDIA NVOF', rebuild: true, group: 'Optical flow · motion estimation' },
        { k: 'amdHalf', label: 'AMD performance profile · half width and height', type: 'toggle', def: false, group: 'Optical flow · motion estimation', when: p => p.flow.startsWith('AMD') },
        { k: 'flowQ', label: 'Motion estimation quality', type: 'seg', opts: ['performance', 'balance', 'quality'], def: 'balance', group: 'Optical flow · motion estimation' },
        { k: 'cadence', label: 'Content rhythm', type: 'select', opts: ['Take source timestamp', 'Automatically identify content rhythm', 'Recognize 30fps content cadence', 'Recognize 50fps content cadence', 'Recognize 60fps content cadence', 'capture 60→30fps processing (PS5 30 frames)'], def: 'Take source timestamp', group: 'Optical flow · motion estimation' },
        { k: 'lowQueue', label: 'low latency queue', type: 'toggle', def: false, group: 'Display synchronization and output upper limit', sub: 'Reduce queuing; this machine cannot be accepted' },
        { k: 'vsync', label: 'show sync', type: 'seg', opts: ['allowed to tear', 'vertical sync', 'automatic'], def: 'automatic', group: 'Display synchronization and output upper limit' },
        { k: 'cap', label: 'Output upper limit', type: 'seg', opts: ['closure', 'follow monitor', 'Customize'], def: 'follow monitor', group: 'Display synchronization and output upper limit' },
        { k: 'capFps', label: 'Custom upper limit', type: 'number', unit: 'FPS', def: '141.000', group: 'Display synchronization and output upper limit', when: p => p.cap === 'Customize' }
      ]
    }
  },
  fgModes: [
    { id: 'off', name: 'close', note: '' },
    { id: '2X', name: '2X', note: 'DLSS frame generation' },
    { id: '3X', name: '3X', note: 'DLSS multiframe' },
    { id: '4X', name: '4X', note: 'DLSS multiframe' },
    { id: '6X', name: '6X', note: 'DLSS only · RTX 50 · Experimental', exp: true }
  ],
  // Presets are saved in Pro mode; the minimal-mode "preset" pill only picks one.
  presets: [
    { id: 'off', name: 'original painting', note: 'All enhancements turned off', kind: 'list', builtin: true },
    { id: 'smooth', name: 'Smooth', note: 'super resolution 2K · frame generation 2X', kind: 'list', builtin: true },
    { id: 'balanced', name: 'balanced', note: 'super resolution 4K · NR 1 layer · frame generation 2X', kind: 'list', builtin: true },
    { id: 'max', name: 'extreme', note: 'super resolution 4K · NR 2 layers · HDR · frame generation 2X', kind: 'list', builtin: true },
    { id: 'night', name: 'night games', note: 'Saved September 24th · super resolution 4K · NR 1 layer', kind: 'list' },
    { id: 'movie', name: '4K movies', note: 'Saved on September 20th · super resolution 4K · Color correction', kind: 'list' },
    { id: 'n-grade', name: 'Dual toning of first and last', note: 'Color grading → super resolution → NR×2 → HDR → Color grading → frame generation', kind: 'node' },
    { id: 'n-nrfirst', name: 'NR first', note: 'NR → super resolution → frame generation', kind: 'node' }
  ]
};

(function () {
  const mk = (type, over = {}, extra = {}) => {
    const t = VY_REG.types[type]; const p = {};
    t.params.forEach(x => p[x.k] = x.def);
    Object.assign(p, over);
    return Object.assign({ id: type + '-' + Math.random().toString(36).slice(2, 7), type, on: true, p }, extra);
  };
  window.VY_MK = mk;
  // List view: the fixed product order (SR → NR layers → protect → HDR → FG).
  window.VY_DEFAULT_CHAIN = () => [
    mk('sr', { target: '4K', q: '3' }),
    mk('nr', { intensity: .8 }),
    mk('nr', { intensity: .35, style: '1' }),
    mk('protect', { count: 1 }),
    mk('vhdr', {}),
    mk('fg', {})
  ];
})();
