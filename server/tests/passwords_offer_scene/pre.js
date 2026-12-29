// pre.js — goes before the theme bundle in tests/app_scene_headless.sh passwords_offer_scene (a test tool, never shipped): nothing of
// this computer in the pictures. Passwords, its broker and lord-vault are the real ones.
(function () {
  if (lord.disks) lord.disks.list = () => [];
  lord.fs.mounts = lord.fs.volumes = () => [];
})();
