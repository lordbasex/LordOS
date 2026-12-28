// pre.js — goes before the theme bundle in tests/app_scene_headless.sh source_shots_scene (a test tool, never shipped):
// made-up microphones, cameras and pictures in place of every native that could open a real one. It also keeps which
// text each node shows and where it hangs, so driver.js can find and click them.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });

  const S = { texts, parent, gone: [], none: false, deny: {}, metered: -1, opened: [] };
  const MICS = [
    { index: 1, name: 'alsa_input.builtin', description: 'Built-in Audio' },
    { index: 2, name: 'alsa_input.faro', description: 'Faro USB Microphone' },
    { index: 3, name: 'alsa_input.luma', description: 'Luma HD Webcam Microphone' },
    { index: 4, name: 'lordos_voice_isolation', description: 'LordOS Noise Reduction' },
  ];
  S.state = () => {
    const list = S.none ? [] : MICS.filter((m) => !S.gone.includes(m.name));
    const def = list[0]?.name || '';
    return { connected: true, inputs: [], outputs: [], cards: [], defaultSink: 'alsa_output.desk', defaultSource: def,
      sinks: [{ index: 20, name: 'alsa_output.desk', description: 'Desk Speakers', default: true, level: 0.6, mute: false, volume: [0.6, 0.6], ports: [], hasVolume: true }],
      sources: list.map((m) => ({ ...m, monitorOf: -1, default: m.name === def, level: 0.7, mute: false, volume: [0.7], ports: [], hasVolume: true })) };
  };
  // as lord-server: an app's level needs its permission
  const may = (app, perm) => (S.deny[`${app}.${perm}`] || 'allow') === 'allow';
  const stub = { state: S.state, meter: (i, app) => { if (typeof i === 'number' && i >= 0 && app && !may(app, 'microphone')) return false; S.metered = typeof i === 'number' ? i : -1; return true; } };
  for (const k of ['setVolume', 'setMute', 'setDefault', 'setPort', 'setProfile', 'move', 'play', 'spectrum', 'scheme']) stub[k] = () => true;
  lord.sound = stub;
  const CAMS = [{ device: '/dev/video90', name: 'Luma HD Webcam', bus: 'usb-1' }, { device: '/dev/video91', name: 'Boreal 4K Camera', bus: 'usb-2' },
    { device: 'studio', name: 'LordOS Studio', bus: 'studio', studio: true }];
  const STILL = { '/dev/video90': 'a.png', '/dev/video91': 'b.png', studio: 'c.png' };
  const still = (app, f) => lord.media.image(app, `${lord.fs.home()}/${f}`);
  lord.media.camerasAsync = null;
  lord.media.cameras = () => (S.none ? [] : CAMS.filter((c) => !S.gone.includes(c.bus)));
  lord.media.camera = (app, dev) => still(app, STILL[dev]);
  for (const k of ['audioRecord', 'screenRecord', 'cameraRecord', 'photo']) lord.media[k] = () => { S.opened.push(k); return 0; };
  lord.studio = Object.assign(lord.studio || {}, { status: () => ({ available: true, gpu: true, faces: true, loopback: 'ready', sources: [], apps: [], fps: 0, hub: 0 }),
    set: () => true, setBackground: () => true, endPreview: () => true, preview: () => (S.none ? 0 : still('studio', 'c.png')) });
  const get = lord.perms.get;
  lord.perms.get = (app, perm) => S.deny[`${app}.${perm}`] || (perm === 'camera' || perm === 'microphone' ? 'allow' : get(app, perm));
  // nobody's account shows in a picture
  const info = lord.system.info;
  if (info) lord.system.info = () => ({ ...info(), user: 'ana', fullName: 'Ana' });
  if (lord.users) lord.users.list = () => ({ users: [{ name: 'ana', full: 'Ana', uid: 1000, admin: true, self: true }], autologin: '' });
  globalThis.__appScene = S;
})();
