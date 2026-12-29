// pre.js — goes before the theme bundle in tests/app_scene_headless.sh sysinfo_answers_scene (a test tool, never shipped):
// a made-up laptop's report, so nothing of the computer that runs it is read or shown, and which text each node shows.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  const report = {
    schema: 1, date: '2026-12-29', machine: { vendor: 'Example', product: 'Laptop 14', chassis: 'laptop', firmware: 'uefi', efiBits: 64, secureBoot: false, virtualization: '' },
    cpu: { model: 'Example CPU', vendor: 'GenuineIntel', arch: 'x86_64', threads: 4 }, memory: { totalKB: 8010000, swapKB: 0, zram: [] },
    gpus: [{ card: 'card0', bus: 'pci', vendorId: '8086', deviceId: '1626', vendor: 'Intel', device: 'Example Graphics', driver: 'i915', bootVga: true, renderNode: true, connectors: 2, connected: 1 }],
    displays: [], storage: [], network: [{ kind: 'wifi', driver: 'iwlwifi', up: true }], audio: ['HDA Intel'], bluetooth: [], usb: [], power: [], thermal: [],
    pci: [{ class: '048000', vendorId: '14e4', deviceId: '1570', vendor: 'Broadcom', device: 'Camera', driver: '' }],
    parts: { cameras: 0, touchpad: true, keyboardLight: true, touchBar: true, wakes: 2, packages: [] },
    software: { kernel: '6.12', lordos: '0.8.10.6-beta', live: false, bootMedium: 'internal' }, session: { composition: 'gpu' },
  };
  if (lord.sysinfo) { lord.sysinfo.report = () => report; lord.sysinfo.markdown = () => '# Example'; if (lord.sysinfo.bench) lord.sysinfo.bench.saved = () => null; }
  const seen = { opened: 0 };
  if (lord.apps) lord.apps.launchWith = () => { seen.opened++; return false; };
  globalThis.__appScene = { texts, parent, seen };
})();
