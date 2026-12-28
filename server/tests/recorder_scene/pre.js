// pre.js — goes before the theme bundle in tests/recorder_headless.sh (a test tool, never shipped): the Voice Recorder's
// pictures with four made-up microphones. No microphone is opened (audioRecord is a stub that says it records), and
// there are no disks. It also keeps which text each node shows, so driver.js can click them.
(function () {
  const MICS = [
    { index: 1, name: 'alsa_input.pci', description: 'Built-in Audio Analog Stereo' },
    { index: 2, name: 'lordos_voice_isolation', description: 'LordOS Noise Reduction' },
    { index: 3, name: 'alsa_input.c930e', description: 'Webcam C930e Analog Stereo' },
    { index: 4, name: 'alsa_input.usb', description: 'USB Advanced Audio Device Analog Stereo' },
  ];
  globalThis.__recState = (gone) => ({ connected: true, sinks: [], inputs: [], outputs: [], cards: [], defaultSource: 'alsa_input.usb',
    sources: MICS.filter((m) => m.name !== gone).map((m) => ({ ...m, monitorOf: -1, default: m.name === 'alsa_input.usb', level: 0.5, mute: false, ports: [] })) });
  lord.sound.state = () => globalThis.__recState();
  lord.media.audioRecord = () => 9001;
  const info = lord.media.info;
  lord.media.info = (id) => (id === 9001 ? null : info(id));
  lord.media.close = ((real) => (id) => (id === 9001 ? true : real(id)))(lord.media.close);
  lord.fs.volumes = () => [];
  if (lord.disks) lord.disks.list = () => [];
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  globalThis.__recScene = { texts, parent };
})();
