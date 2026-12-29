// pre.js — goes before the theme bundle in tests/app_scene_headless.sh vault_fill_scene (a test tool, never shipped): nothing of this
// computer in the pictures. lord-vault, the Terminal and lord.secret are the real ones.
(function () {
  if (lord.disks) lord.disks.list = () => [];
  lord.fs.mounts = lord.fs.volumes = () => [];
})();
