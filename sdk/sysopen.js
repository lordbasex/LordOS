// sysopen.js — opening things for the isolated system apps (docs/PRIVACY.md, "System apps in their
// own process"). Mail, Calendar, Contacts and Reminders run as `lord-server --app <id>` and cannot
// open files or other apps themselves; lord-server checks what they ask (sec/brokermail.c) and the
// session does it here:
//
//   openFileWithApps(path, name, opts)   the same rules as Files: our apps for documents, images and media,
//                                  the default app for the rest, otherwise reveal it in Files. Used by
//                                  Mail in-process and, for the isolated Mail, on a cached attachment
//                                  lord-server validated ("mailopen" broker event). opts.reveal false: never
//                                  Files (false when no app opens it); opts.single: Photos shows that image
//                                  alone, not its folder's other pictures (a note's attachments, GitHub #238).
//   revealPath(path)               Files on the folder that holds path
//   openFolder(path)               Files on the folder itself (Machines' Open Transfer Folder)
//   "launch" broker event          one of these apps opens another one with args (no paths).
//   openGuidePage(key)             one of Mail's app-password pages (sdk/mailguidemodel.js) in the default browser. An
//                                  isolated app has no lord.apps.launchUri: it asks the session with a "launch" to Mail
//                                  carrying only { guidePage: key }, and the session opens that key's fixed address from
//                                  its own table, never an address the app sends (anything else is dropped).
import { wm, getApp } from './windows.js';
import * as fs from './fs.js';
import { defaultOpenerId, defaultFor, nativeOf } from './defaults.js';
import { events as calendarEvents } from './calendar.js';
import { books as addressBooks, contacts } from './contacts.js';
import { runsCode } from './runscode.js';
import { guidePageUrl } from './mailguidemodel.js';
import { isArchive } from './archive.js';
import { safesAvailable } from './safenative.js';
import { openVaultFile, isVaultFile } from './vaultopen.js';
import { notedOpening } from './launching.js';

const bare = (def) => def.replace(/\.desktop$/, '');

export const revealPath = (path) => wm.open('files', { new: true, args: { path: fs.parent(path), select: fs.basename(path), nonce: Date.now() } });
export const openFolder = (path) => wm.open('files', { new: true, args: { path, nonce: Date.now() } });

// A web address, in the default browser. False if there isn't one, or the address has characters that aren't allowed.
export function openUrl(url) {
  try {
    const def = defaultOpenerId('x-scheme-handler/https');
    return !!def && notedOpening(bare(def), lord.apps.launchUri(bare(def), url));
  } catch (e) { return false; }
}

// The calendar app from the clock's panel (issue #58): Settings → Default Apps → Calendar, LordOS Calendar unless the
// user chose another one (Thunderbird…). `at` (ms) is the day clicked; only our own Calendar can go to it.
export function openCalendarApp(at) {
  let def = null;
  try { def = defaultFor('calendar'); } catch (e) { def = null; }
  const native = nativeOf(def);
  if (def && !native) {
    // true only when it started (a terminal app answers with a Terminal token instead, which isn't opened from here)
    try { if (notedOpening(bare(def), lord.apps.launch(bare(def))) === true) return true; } catch (e) { /* not installed any more */ }
  }
  if (!getApp('calendar')) return false;
  wm.open('calendar', at ? { args: { at } } : undefined);
  return true;
}

export function openFileWithApps(path, name, opts = {}) {
  const n = String(name || path).toLowerCase();
  // opts.untrusted: the file came from content (a note, a mail): a file that would run (by its shown name OR its real
  // file name) never reaches any opener; it is shown in Files, or nothing when the caller asked for no reveal
  if (opts.untrusted && (runsCode(n) || runsCode(String(path || '').split('/').pop()))) return opts.reveal === false ? false : revealPath(path);
  // a safe (docs/ENCRYPTED-DISKS.md): Files asks how to open it
  if (/[^/]\.safe$/.test(n) && safesAvailable()) return wm.open('files', { new: true, args: { path: fs.parent(path), safe: path, nonce: Date.now() } });
  if (/\.pdf$/.test(n) && getApp('pdf')) return wm.open('pdf', { new: true, args: { path } });
  if (/\.(png|jpe?g|gif|webp|bmp|heic|heif|avif|tiff?)$/.test(n) && getApp('photos')) {
    return wm.open('photos', { new: true, args: opts.single ? { path, single: true, nonce: Date.now() } : { path } });
  }
  if (/\.(mp3|ogg|flac|wav|m4a|opus|mp4|mkv|webm|mov|avi)$/.test(n) && getApp('player')) return wm.open('player', { args: { path } });
  if (/\.(txt|md|csv|log|json|xml|ya?ml|c|h|js|py|sh)$/.test(n) && getApp('editor')) return wm.open('editor', { args: { path } });
  if (/\.ics$/.test(n) && getApp('calendar')) { calendarEvents.importFile(path).then(() => wm.open('calendar')).catch(() => revealPath(path)); return true; }
  if (/\.vcf$/.test(n) && getApp('contacts')) {
    addressBooks.list().then((b) => (b[0] ? contacts.importFile(path, b[0].id) : null)).then(() => wm.open('contacts')).catch(() => revealPath(path));
    return true;
  }
  try {
    const def = defaultOpenerId(typeof lord !== 'undefined' && lord.mime ? lord.mime.guess(n) : '');
    const native = nativeOf(def);
    if (native === 'passwords' && getApp(native)) return openVaultFile(path);      // it asks; it is never given the path
    if (native && getApp(native)) return wm.open(native, { new: true, args: { path } });
    if (!def && isVaultFile(n) && getApp('passwords')) return openVaultFile(path);      // the older .kdb: Passwords says why it can't
    if (def && notedOpening(bare(def), lord.apps.launchWith(bare(def), path))) return true;
    // an archive no app is chosen for: Files browses it, as a double click there does (a Linux app's "open the
    // download" comes here through lord-open and the portal)
    if (!def && isArchive(fs.basename(path)) && getApp('files')) return wm.open('files', { new: true, args: { path, nonce: Date.now() } });
    if (lord.apps.launchWith('', path)) return true;
  } catch (e) { /* no default app */ }
  if (opts.reveal === false) return false;
  return revealPath(path);
}

// Mail's app-password guide: the page for that key, or false (no browser, or not one of the guide's pages)
export function openGuidePage(key) {
  if (!guidePageUrl(key)) return false;
  if (typeof lord !== 'undefined' && typeof lord.appId === 'string' && lord.broker && typeof lord.broker.openApp === 'function') {
    try { return !!lord.broker.openApp('mail', JSON.stringify({ guidePage: key }), false); } catch (e) { return false; }
  }
  return openUrl(guidePageUrl(key));
}

// the session side (privacy.js forwards these broker events here)
const SYSTEM_APPS = ['mail', 'calendar', 'contacts', 'reminders'];
if (typeof globalThis !== 'undefined') {
  globalThis.__lordSysOpen = (kind, data) => {
    if (!data) return;
    if (kind === 'mailopen' && typeof data.path === 'string') openFileWithApps(data.path, data.name, { untrusted: true });
    else if (kind === 'launch' && data.app === 'mail' && data.args && typeof data.args === 'object' && 'guidePage' in data.args) {
      const url = guidePageUrl(data.args.guidePage);      // only the guide's own fixed pages; the window doesn't open
      if (url) openUrl(url);
    } else if (kind === 'launch' && data.app === 'passwords') {      // from Mail: the window, with nothing chosen in it
      if (getApp('passwords')) wm.open('passwords');
    } else if (kind === 'launch' && SYSTEM_APPS.includes(data.app) && getApp(data.app)) {
      const args = data.args && typeof data.args === 'object' ? data.args : {};
      wm.open(data.app, data.new ? { new: true, args } : { args });
    }
  };
}
