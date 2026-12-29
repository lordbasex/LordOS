// pre.js — goes before the theme bundle in tests/app_scene_headless.sh backup_safes_scene (a test tool, never shipped):
// keeps which text each node shows, so driver.js can read Backups' lines.
(function () {
  const texts = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('destroy', (id) => texts.delete(id));
  // the disks of whoever runs it are neither listed nor in the pictures
  Object.assign(lord.fs, { volumes: () => [], mounts: () => [] });
  if (lord.disks) lord.disks = { ...lord.disks, list: () => [], watch: () => {} };
  globalThis.__appScene = { texts };
})();
