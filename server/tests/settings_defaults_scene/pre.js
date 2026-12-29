// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_defaults_scene (a test tool, never shipped):
// a made-up KeePassXC among the installed programs, and the default apps kept here instead of in ~/.config.
(function () {
  const chosen = new Map(), OTHER = 'org.keepassxc.KeePassXC';
  globalThis.__defaults = { chosen, launched: [] };
  lord.apps.linux = () => [{ id: OTHER, name: 'KeePassXC', comment: '', categories: 'Utility;Security;', mimeTypes: 'application/x-keepass2;', icon: '', keywords: '' }];
  // nothing of this computer in the pictures: no disk, and a made-up account
  if (lord.disks) lord.disks.list = () => [];
  lord.fs.mounts = lord.fs.volumes = () => [];
  if (lord.users) lord.users.list = () => ({ users: [] });
  { const real = lord.system.info; lord.system.info = (...x) => ({ ...real(...x), user: 'ana', fullName: 'Ana', hostname: 'demo' }); }
  lord.apps.launchWith = (id, path) => { globalThis.__defaults.launched.push([id, path]); return true; };
  Object.assign(lord.mime, {
    get: (m) => chosen.get(m) || null,
    set: (m, id) => { chosen.set(m, id); return true; },
    unset: (m) => { chosen.delete(m); return true; },
    resolve: (m) => (chosen.has(m) ? { id: chosen.get(m), explicit: true, source: 'user' } : m === 'application/x-keepass2' ? { id: `${OTHER}.desktop`, explicit: false, source: 'declared' } : null),
  });
})();
