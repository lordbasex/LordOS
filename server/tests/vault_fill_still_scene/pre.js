// pre.js — goes before the theme bundle in tests/app_scene_headless.sh vault_fill_still_scene (a test tool, never shipped): the shell's
// timers can be held (__still(true)), so that nothing in JavaScript wakes lord-server's main loop: a screen where nothing happens
(function () {
  if (lord.disks) lord.disks.list = () => [];
  lord.fs.mounts = lord.fs.volumes = () => [];
  const real = globalThis.setTimeout, stop = globalThis.clearTimeout, all = new Map();
  let next = 1, still = false, held = [];
  const arm = (id) => { const x = all.get(id); if (!x) return; if (still) { held.push(id); return; } x.at = real(() => due(id), x.ms); };
  const due = (id) => { const x = all.get(id); if (!x) return; if (still) { held.push(id); return; } if (x.every) { try { x.fn(...x.args); } finally { arm(id); } } else { all.delete(id); x.fn(...x.args); } };
  const add = (every) => (fn, ms = 0, ...args) => { const id = next++; all.set(id, { fn, ms, args, every }); arm(id); return id; };
  const drop = (id) => { const x = all.get(id); if (x) { all.delete(id); stop(x.at); } };
  globalThis.setTimeout = add(false); globalThis.setInterval = add(true); globalThis.clearTimeout = globalThis.clearInterval = drop;
  globalThis.__still = (on) => {
    if (on) { for (const [id, x] of all) { stop(x.at); if (!held.includes(id)) held.push(id); } still = true; return; }
    still = false;
    for (const id of held.splice(0)) arm(id);
  };
  globalThis.__guard = (fn, ms) => real(fn, ms);      // the one that isn't held: the scene ends even if nothing wakes
})();
