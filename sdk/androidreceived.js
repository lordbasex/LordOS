// androidreceived.js — "Show in Files" for files Android apps share with LordOS (LordBridge's
// docs/proto/android-share-dnd.md: Android's Share → LordOS; lord-droid writes them into ~/Android/Received as the
// person). Watches the folder read-only (lord.fs.watch, no names) while it exists, lists it again on a change and tells
// the person once per batch; files already there when the shell started are never announced. The rules are in
// androidsharemodel.js.
import { watch, listAsync, statAsync, home } from './fs.js';
import { notify } from './notify.js';
import { t } from './i18n.js';
import { revealPath } from './sysopen.js';
import { RECEIVED_DIR, receivedNames, receivedNew, receivedNotice, receivedBaseline } from './androidsharemodel.js';

const SETTLE_MS = 1500;      // one notice for a batch that lands over a moment
const LOOK_MS = 5000;        // the folder appears when Android first receives something: looked for this often (one stat)

let started = false, stop = null, seen = null, settle = 0, look = 0;

function dir() { try { return `${home()}/${RECEIVED_DIR}`; } catch (e) { return ''; } }

function announce(d) {
  listAsync(d).then((entries) => {
    const now = receivedNames(entries);
    const fresh = seen ? receivedNew(seen, now) : [];
    seen = now;
    const n = receivedNotice(fresh);
    if (!n) return;
    notify({
      app: 'files',
      title: t('files.androidShare.received.title'),
      body: t(n.key, n.vars),
      defaultAction: { id: 'show', run: () => revealPath(`${d}/${n.select}`) },
      actions: [{ id: 'show', label: t('files.androidShare.received.show'), run: () => revealPath(`${d}/${n.select}`) }],
    });
  }).catch(() => { /* listed again on the next change */ });
}

// later: the folder appeared after the shell started (its files are the new ones: receivedBaseline)
function begin(d, later) {
  try {
    stop = watch(d, (ev) => {
      if (ev && ev.gone) { if (stop) stop(); stop = null; seen = null; schedule(); return; }
      clearTimeout(settle);
      settle = setTimeout(() => announce(d), SETTLE_MS);
    });
  } catch (e) { stop = null; schedule(); return; }
  if (later) { seen = receivedBaseline([], true); announce(d); return; }
  listAsync(d).then((entries) => { if (!seen) seen = receivedBaseline(entries, false); }).catch(() => { seen = new Set(); });
}

function schedule() {
  clearTimeout(look);
  look = setTimeout(lookFor, LOOK_MS);
}

let first = true;     // the look at the shell's start: what is there then is old
function lookFor() {
  const d = dir();
  if (!d || stop) return;
  const later = !first;
  first = false;
  statAsync(d).then((s) => { if (s && s.dir) begin(d, later); else schedule(); }).catch(() => schedule());
}

export function startAndroidReceived() {
  if (started || typeof lord === 'undefined' || !lord.fs || !lord.android) return;   // no lord.android: no Android here
  started = true;
  lookFor();
}
