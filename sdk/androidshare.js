// androidshare.js — files from LordOS to Android apps (LordBridge's docs/proto/android-share-dnd.md; the rules in
// androidsharemodel.js). lord-server copies the files into ~/Android/From LordOS/<drop-id>/ and asks Android to open the
// app's own share screen (lord.android, server/src/droid/droidshare.h); no path of the person's reaches Android.
//
//   shareTargets(paths)        Promise of the installed Android apps' packages whose SEND handlers take these files
//   shareTargetsWhenUp(paths, o)  the same, waiting while Android is still starting (QA R13 SH-2)
//   shareWith(pkg, paths)      Promise of lord-server's answer ({ ok, why, pkg }); tells the person when it fails
//   androidShareEvent(d)       a drop on an Android window ('androidshare' on window 0, sdk/wayland.js): told the same way
//
// Hands, agents and Alma never share with Android apps (S7): lord-server refuses both calls to an agent's input
// (hands_native_guard) and the picker is 'never' to them (sdk/androidsharepick.jsx).
import { workerReply } from './fs.js';
import { notify } from './notify.js';
import { t } from './i18n.js';
import { androidApps, shareNotice, shareRaises, startStep, startingWhy, STARTING_RETRY_MS } from './androidsharemodel.js';
import { launcherAppsNow } from './apps.js';
import { refreshAndroidSys } from './androidsys.js';
import { raiseAndroidWindow } from './android.js';

const native = () => (typeof lord !== 'undefined' && lord.android) || null;
export const androidShareAvailable = () => !!native() && typeof native().share === 'function';

function ask(fn, ...args) {
  const a = native();
  if (!a || typeof a[fn] !== 'function') return Promise.resolve({ why: 'failed' });
  let r;
  try { r = a[fn](...args); } catch (e) { return Promise.resolve({ why: e && e.code === 'hands.refused' ? 'agent' : 'failed' }); }
  if (r && r.req > 0) return workerReply(r.req).catch(() => ({ why: 'failed' }));
  return Promise.resolve(r && r.why ? r : { why: 'failed' });
}

export function shareTargets(paths) {
  return ask('shareTargets', paths).then((r) => (Array.isArray(r.packages) ? { packages: r.packages } : { why: r.why || 'failed' }));
}

// (QA Round 13, SH-2) shareTargets while Android may still be starting (androidsharemodel.js startStep): waits for it
// and asks again, at most STARTING_WAIT_MS; starting() is called while it waits, live() false stops (the sheet closed:
// null). Never starts or wakes Android.
export async function shareTargetsWhenUp(paths, { starting = () => {}, live = () => true } = {}) {
  const t0 = Date.now();
  let answer = null;
  for (;;) {
    if (!live()) return null;
    const step = startStep(answer, refreshAndroidSys(), Date.now() - t0);
    if (step === 'ask') { answer = await shareTargets(paths); continue; }
    if (step === 'done') return answer;
    if (step === 'starting') return { why: 'starting' };
    starting();
    answer = null;
    await new Promise((r) => setTimeout(r, STARTING_RETRY_MS));
  }
}

const nameOf = (pkg) => {
  try { return androidApps(launcherAppsNow()).find((r) => r.pkg === pkg)?.name || pkg; } catch (e) { return pkg; }
};
function tell(answer) {
  // shared: that app's window to the front (its share screen is in it; QA Round 8 Z-2). A new task's window maps in
  // front by itself.
  const to = shareRaises(answer);
  if (to) { try { raiseAndroidWindow(`waydroid.${to}`); } catch (e) { /* nothing to raise */ } }
  const st = refreshAndroidSys() || {};
  const a = answer && answer.why ? { ...answer, why: startingWhy(answer, st) } : answer;
  const n = shareNotice(a, nameOf(a && a.pkg), !!(a && a.why === 'off' && st.frozen));
  if (!n) return;
  notify({ app: 'files', title: t('files.androidShare.title'), body: t(n.key, n.vars), timeout: 8000 });
}

export function shareWith(pkg, paths) {
  return ask('share', pkg, paths).then((r) => { tell({ ...r, pkg }); return r; });
}

export function androidShareEvent(d) {
  if (!d) return;
  if (d.req > 0) { workerReply(d.req).catch(() => ({ why: 'failed', pkg: d.pkg })).then((r) => tell({ ...r, pkg: r.pkg || d.pkg })); return; }
  tell(d);
}
