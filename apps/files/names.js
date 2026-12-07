// names.js — moved to the SDK (sdk/filenames.js), shared with the desktop's icons; kept for Files' imports and tests.
export * from '../../sdk/filenames.js';
import { displayName } from '../../sdk/deskiconsmodel.js';

// The name Files shows for an entry (views, Info, Quick Look): the desktop's rule (sdk/deskiconsmodel.js
// displayName), so a name with bidi controls ("invoice‮fdp.exe") never shows as "invoiceexe.pdf" and control
// characters show as U+FFFD; the extension is left out when Files' "show extensions" is off (not for folders or
// apps). Operations, renaming and drag and drop keep using e.name.
export function shownFileName(e, showExtensions = true) {
  const name = e && typeof e.name === 'string' ? e.name : '';
  if (!name) return '';
  return displayName(name, { hideExtension: !showExtensions && !e.app, dir: !!e.dir });
}
