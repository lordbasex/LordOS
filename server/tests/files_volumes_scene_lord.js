// files_volumes_scene_lord.js — imported first by tests/files_volumes_scene.mjs: the sidebar scene's lord.fs, and
// Files' English texts, so that the status bar shows its free space as a number.
import './files_sidebar_scene_lord.js';
globalThis.lord.locale.catalog = (lang, ns) => (ns === 'files' ? JSON.stringify({ 'status.free': '{free} available' }) : null);
