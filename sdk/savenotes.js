// savenotes.js — what the desktop says about files being written to a slow disk (docs/FILES.md "Saving"): one that failed with no
// window left to say it, a log out that waits for them, and at the sign-in after it, that some weren't saved.
import * as fs from './fs.js';
import { t } from './i18n.js';
import { notify } from './notify.js';
import { namesSafe } from './insafe.js';

// its name, unless it may be a safe's: a notice can be read on the lock screen
fs.onSaveLost((path, e) => {
  notify({ app: 'files', title: path && !namesSafe(path) ? t('shell.saves.failed', { name: fs.basename(path) }) : t('shell.saves.failedOther'), body: String(e?.message || ''), sticky: true });
});

// lord-server goes on until they are written, or half a minute (main.c SAVES_LOGOUT_MS)
export function tellSavesWait() {
  if (fs.savesPending()) notify({ app: 'files', title: t('shell.saves.waitTitle'), body: t('shell.saves.waitBody'), sticky: true });
}

// what main.c saves_finish left: only how many, once
const UNSAVED = '.local/state/lordos/unsaved';
export function tellUnsaved() {
  let n = 0;
  try { n = parseInt(fs.read(UNSAVED), 10) || 0; } catch (e) { return; }
  if (!(n > 0)) return;
  try { fs.write(UNSAVED, ''); } catch (e) { /* told again next time */ }
  notify({ app: 'files', title: t('shell.saves.lostTitle'), body: t('shell.saves.lostBody'), sticky: true });
}
