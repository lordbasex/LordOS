// scene_nodisks.js — goes first, before a scene's pre.js, in every tests/*_headless.sh that puts a driver around the desktop (a test tool,
// never shipped): the disks of whoever runs a scene are neither listed nor in its pictures. What lord-server says of the machine's
// disks, volumes, mounts and open safes is left with what is in the scene's own home folder; a scene that shows disks makes them up in
// its pre.js, over this. A scene over a real test disk names it: SCENE_DISKS=STICK (the last part of where it is mounted).
// tests/scene_nodisks_test.mjs checks it, and that no script leaves it out.
(function () {
  const L = globalThis.lord;
  const put = (o, k, f) => {
    if (!o || typeof o[k] !== 'function') return;
    const real = o[k].bind(o), fn = (...a) => f(real, ...a);
    try { o[k] = fn; } catch (e) { /* below */ }
    if (o[k] !== fn) Object.defineProperty(o, k, { value: fn, configurable: true, writable: true });      // (it throws: better no scene than theirs)
  };
  const named = Array.isArray(globalThis.SCENE_DISKS) ? globalThis.SCENE_DISKS : [];
  const home = String(L.fs?.home?.() || '');
  const ours = (p) => typeof p === 'string' && ((home && (p === home || p.startsWith(`${home}/`))) || named.includes(p.split('/').filter(Boolean).pop()));
  const list = (v) => (Array.isArray(v) ? v : []);
  const parts = (d) => (d.partitions?.length ? d.partitions : [d]);
  put(L.fs, 'volumes', (real) => list(real()).filter((v) => ours(v.path)));
  put(L.fs, 'mounts', (real) => list(real()).filter((m) => m.path === '/' || ours(m.path)));
  put(L.disks, 'list', (real) => (named.length ? list(real()).filter((d) => parts(d).some((p) => ours(p.mountpoint))) : []));
  put(L.clean, 'volumes', (real) => list(real()).filter((v) => v.path === '/' || ours(v.path)));
  put(L.safe, 'list', (real) => list(real()).filter((s) => ours(s.path ?? s.file)));
  put(L.monitor, 'sample', (real) => { const s = real(); return s?.disk ? { ...s, disk: { ...s.disk, disks: [] } } : s; });
  put(L.monitor, 'diskTemps', (real) => { const r = real(); return r?.disks ? { ...r, disks: [] } : r; });
  put(L.sysinfo, 'report', (real, ...a) => { const r = real(...a); return r?.storage ? { ...r, storage: [] } : r; });
  put(L.sysinfo, 'markdown', () => '');
})();
