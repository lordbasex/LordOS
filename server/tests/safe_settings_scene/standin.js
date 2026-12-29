// standin.js — goes before the theme bundle in tests/app_scene_headless.sh safe_settings_scene (a test tool, never shipped): safes_scene's stand-in
// for lord.safe, its keyboard and its made-up disks, and with them backups that don't exist. IT ENCRYPTS NOTHING.
import '../safes_scene/pre.js';
import { installSafeStandin as install } from '../safes_scene/standin.js';
import { withNextCalls } from './nextcalls.js';
// SAFE_CALLS=next (setup.sh): with the optional calls too. Without, only the ones of 0.8.10.5, and nothing that needs the others is to be seen
const NEXT = (() => { try { return !!lord.fs.stat(`${lord.fs.home()}/.scene-next`); } catch (e) { return false; } })();
export const installSafeStandin = () => install(NEXT ? withNextCalls : undefined);

const H = lord.fs.home(), DAY = 86400;
// a development tree draws only the glyphs of the system's folders and of this home (setup.sh put them there); installed, asset: is one of them
{ const real = lord.setProp; lord.setProp = (id, k, v) => real(id, k, k === 'src' && typeof v === 'string' ? v.replace(':asset:safes/symbols/', `:${H}/.local/share/icons/safes/`) : v); }
// Backups: three of them, and the oldest is from before the newest way in was added
const now = Math.floor(Date.now() / 1000);
globalThis.__sceneBackup = { dest: '/run/media/alex/Backups', exclude: [], snaps: [[2, 1], [1, 3], [0, 40]].map(([id, d]) => ({ id: `s${id}`, time: now - d * DAY })), has: ['Papers.safe'] };
const B = globalThis.__sceneBackup;
Object.assign(lord.backup, {
  status: () => ({ state: 'idle', dest: B.dest, checking: false, destAvailable: true, reads: 1 }), config: () => ({ dest: B.dest, exclude: B.exclude, interval: 'daily' }),
  list: () => B.snaps, ls: () => B.has.map((name) => ({ name, dir: false, size: 1, mtime: 1 })),
});
