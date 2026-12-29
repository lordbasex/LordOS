// ops.js — what the Files windows share: the file clipboard and copy jobs in progress (the SDK's, sdk/fileops.js, shared
// with the desktop's icons), color tags and opening files with the right app.
import { bundleFor, createStore, fs, wm, launchApp, archive, defaultOpenerId, nativeOf, openVaultFile, isVaultFile, appsOff, openersAvailable, offerActivate,
  openProvidersFor, suggestedProviderFor, defaultProviderFor, openHintsFor, openWithFlatpak, namesSafe, safeGate, onFileMoved, safeMoves,
  fsVersion, bumpFiles as bump, fileClipboard, copyFiles, cutFiles, canPasteFiles as canPaste, freeName, fileJobState as jobState,
  fileJobsWaiting as jobsWaiting, fileJobErrors as jobErrors, fileJobBar as jobBarOf, cancelFileJob as cancelJob, transferFiles as transfer,
  transferFilesAsking as transferAsking, pastePlan, pasteFiles as paste } from '@lordos/sdk';
import { kindOf, mimesOf, appOpens, isTextual, isImage, isProgram, isForeignProgram } from './kinds.js';
import { quarantineBlocks, androidBlocks } from './quarantine.js';
import { toggledTags, withComment, movedKey } from './tags.js';

// The file clipboard, the copy and move jobs (asking on a taken name, #263), free names and the change counter are the
// SDK's (sdk/fileops.js), shared with the desktop's icons: a cut on the desktop pasted here moves, and the other way round.
export { fsVersion, bump, fileClipboard, copyFiles, cutFiles, canPaste, freeName, jobState, jobsWaiting, jobErrors, jobBarOf, cancelJob, transfer, transferAsking, pastePlan, paste };

// ---- tags (~/.local/share/lordos/tags.json: path → [colors]) ----
const TAGS_FILE = '.local/share/lordos/tags.json';
export const tagStore = createStore((() => {
  try { return JSON.parse(fs.read(TAGS_FILE)); } catch (e) { return {}; }
})());
const tagsGate = safeGate(tagStore.get());       // what is written of a file inside a safe: nothing (sdk/insafe.js)
export const tagsOf = (path) => tagStore.get()[path] || [];
export function toggleTag(paths, color) {
  const kept = paths.filter((p) => !namesSafe(p));      // this file is outside the safe: nothing of what is in one
  if (!kept.length) return;
  const all = toggledTags(tagStore.get(), kept, color);
  tagStore.set(() => all);                 // whole, not merged: a removed last tag stays removed (#181)
  try { fs.mkdir('.local/share/lordos'); fs.write(TAGS_FILE, JSON.stringify(tagsGate(all), null, 1)); } catch (e) { /* no disk */ }
}
// Comments, kept like tags (~/.local/share/lordos/comments.json: path → text).
const COMMENTS_FILE = '.local/share/lordos/comments.json';
export const commentStore = createStore((() => {
  try { return JSON.parse(fs.read(COMMENTS_FILE)); } catch (e) { return {}; }
})());
const commentsGate = safeGate(commentStore.get());
export const commentOf = (path) => commentStore.get()[path] || '';
const saveComments = (all) => {
  commentStore.set(() => all);
  try { fs.mkdir('.local/share/lordos'); fs.write(COMMENTS_FILE, JSON.stringify(commentsGate(all), null, 1)); } catch (e) { /* no disk */ }
};
export function setComment(path, text) { if (!namesSafe(path)) saveComments(withComment(commentStore.get(), path, text)); }
function forgetMarks(path) {
  const off = (m) => Object.fromEntries(Object.entries(m).filter(([k]) => k !== path && !k.startsWith(`${path}/`)));
  const tags = off(tagStore.get()), comments = off(commentStore.get());
  if (Object.keys(tags).length !== Object.keys(tagStore.get()).length) { tagStore.set(() => tags); try { fs.write(TAGS_FILE, JSON.stringify(tagsGate(tags), null, 1)); } catch (e) { /* no disk */ } }
  if (Object.keys(comments).length !== Object.keys(commentStore.get()).length) saveComments(comments);
}
// a file that went into a safe by a drag, a paste, the desktop's icons or Undo: by the shared hook, not by who moved it
onFileMoved((from, to) => { if (namesSafe(to)) forgetMarks(from); });
// Moving or renaming keeps the tags and the comment.
export function moveTags(from, to) {
  if (namesSafe(to)) { forgetMarks(from); return; }     // it goes into a safe: what was said of it outside goes away
  const comments = movedKey(commentStore.get(), from, to);
  if (comments !== commentStore.get()) saveComments(comments);
  const next = movedKey(tagStore.get(), from, to);
  if (next === tagStore.get()) return;
  tagStore.set(() => next);
  try { fs.write(TAGS_FILE, JSON.stringify(tagsGate(next), null, 1)); } catch (e) { /* no disk */ }
}

// a safe renamed or moved from its settings keeps them too (from Files they went already, and there is nothing left to move)
safeMoves.subscribe(() => { const m = safeMoves.get(); if (m) moveTags(m.from, m.to); });

// ---- open ----

// Apps that open an entry: [{ id, label, run }] (the first one is the default).
export function openersFor(e, linuxApps, t) { return openersOf(e, linuxApps, t).list; }

// { list, off }: off names the deactivated LordOS apps (Store → Installed) that would have opened it, left
// out of the list; a file only they open offers to activate one (openEntry).
function openersOf(e, linuxApps, t) {
  const all = [];
  const k = kindOf(e);
  if (k === 'lpk' || k === 'deb') all.push({ id: 'store', label: t('apps.store'), run: () => wm.open('store', { args: { install: e.path } }) });
  // documents (M9): PDFs in the PDF Viewer and fonts in Fonts
  if (k === 'pdf') all.push({ id: 'pdf', label: t('apps.pdf'), run: () => wm.open('pdf', { new: true, args: { path: e.path } }) });
  if (/\.(ttf|otf|ttc|otc)$/i.test(e.name)) all.push({ id: 'fonts', label: t('apps.fonts'), run: () => wm.open('fonts', { args: { path: e.path } }) });
  // media (M9): images in Photos; audio and video in the Player (the defaults)
  if (k === 'image') all.push({ id: 'photos', label: t('apps.photos'), run: () => wm.open('photos', { new: true, args: { path: e.path } }) });
  if (k === 'audio' || k === 'video') all.push({ id: 'player', label: t('apps.player'), run: () => wm.open('player', { args: { path: e.path } }) });
  // a file of passwords: Passwords asks whether to add it (sdk/vaultopen.js). One of KeePass 1 too, to say why it can't
  if (isVaultFile(e.name) && !fs.isRemote(e.path)) all.push({ id: 'passwords', label: t('apps.passwords'), run: () => openVaultFile(e.path) });
  if (isTextual(e) || (k === 'other' && !isProgram(e) && !isForeignProgram(e))) all.push({ id: 'editor', label: t('apps.editor'), run: () => wm.open('editor', { args: { path: e.path } }) });
  // the system's MIME database's type first (lord.mime.guess), then Files' own table: an app that
  // declares either one opens the file (issue #49: an .xlsx had no type of its own here, so WPS and
  // GridCraft, which declare it, were never offered)
  const mimes = mimesOf(e, typeof lord.mime !== 'undefined' && lord.mime.guess ? (n) => lord.mime.guess(n) : null);
  for (const a of linuxApps) {
    if (a.kind === 'linux' && mimes.some((m) => appOpens(a.mimeTypes, m))) all.push({ id: a.id, desktopId: a.desktopId, label: a.name, run: () => lord.apps.launchWith(a.desktopId, e.path) });
    // a Flatpak app sees only that file (lord.apps.launchFlatpakWith lends it with --filesystem, docs/FLATPAK.md); a file
    // whose folder is read-only in the app's view asks first whether the app may change that folder (openWithFlatpak)
    if (a.kind === 'flatpak' && typeof lord.apps.launchFlatpakWith === 'function' && mimes.some((m) => appOpens(a.mimeTypes, m)))
      all.push({ id: a.id, label: a.name, run: () => { openWithFlatpak({ id: a.flatpakId, name: a.name }, e.path); } });
  }
  const { list: out, off } = openersAvailable(all, appsOff());
  // the default app for this type (Settings → Default Apps, ~/.config/mimeapps.list) goes first,
  // marked
  let def = null;
  for (const m of mimes) if ((def = defaultOpenerId(m))) break;
  const native = nativeOf(def);
  const i = def ? out.findIndex((o) => (native ? o.id === native : o.desktopId && `${o.desktopId}.desktop` === def)) : -1;
  // "Open with" providers after the apps (sdk/openwith.js: a machine whose guest tools open files…); the person's
  // "Always open .ext files with …" one goes first, marked, ahead of any app's default
  const chosen = defaultProviderFor(e);
  if (i >= 0 && !chosen) {
    const [d] = out.splice(i, 1);
    out.unshift({ ...d, label: t('prefs.defaults.tag', { name: d.label }), isDefault: true });
  }
  for (const p of openProvidersFor(e)) {
    const o = { id: p.id, label: p.label, run: () => p.open(e), provider: p };
    if (chosen && chosen.id === p.id) out.unshift({ ...o, label: t('prefs.defaults.tag', { name: p.label }), isDefault: true });
    else out.push(o);
  }
  return { list: out, off };
}

export function openEntry(e, ctx) {
  if (e.app) { launchApp(e.id); return; }
  // a file from a Machines guest, or one inside an archive from one (its marks are the archive's: quarantine.js)
  const from = e.arc ? (Array.isArray(e.arc.file) ? e.arc.file[0] : e.arc.file) : e.path;
  if (!e.dir && !e.trash && typeof from === 'string' && !fs.isRemote(from)) {
    let st = null;
    try { st = fs.stat(from); } catch (err) { st = null; }
    if (quarantineBlocks(e, st)) { if (ctx.say) ctx.say(ctx.t('files.fromMachineNoRun', { name: e.name, machine: st.fromMachine || '?' })); return; }
    let home = '';
    try { home = fs.home(); } catch (err) { home = ''; }
    if (androidBlocks({ ...e, path: from }, home)) { if (ctx.say) ctx.say(ctx.t('files.fromAndroidNoRun', { name: e.name })); return; }
  }
  // archives (M9): browsed like a folder; what is inside is extracted to the cache when opened
  if (e.arc) { if (e.dir) ctx.navigate({ type: 'archive', path: e.arc.file, inner: e.arc.inner }); else ctx.openArc(e); return; }
  // a bundle (a machine's folder): its app opens it; Open in New Tab still goes in
  if (e.dir && !e.trash) { const b = bundleFor(e); if (b) { b.open(e.path); return; } }
  if (e.dir) { ctx.navigate({ type: 'dir', path: e.path }); return; }
  if (!e.trash && archive.isArchive(e.name)) { ctx.navigate({ type: 'archive', path: e.path, inner: '' }); return; }
  const { list, off } = openersOf(e, ctx.linuxApps, ctx.t);
  // the person's "Always open .ext files with …" provider; one that starts something first (an off machine) asks
  const chosen = list[0]?.provider && list[0].isDefault ? list[0].provider : null;
  if (chosen) {
    if (ctx.askProvider && chosen.needsStart && chosen.needsStart() === true) ctx.askProvider(e, chosen, { start: true });
    else chosen.open(e);
    return;
  }
  const apps = list.filter((o) => !o.provider);
  // no app here opens it, but a provider is its natural handler (a program for another system and a machine that runs
  // it): offered, with "Always open .ext files with …"
  const suggested = !apps.length ? suggestedProviderFor(e) : null;
  if (suggested && ctx.askProvider) { ctx.askProvider(e, suggested, { start: suggested.needsStart?.() === true, offerAlways: true }); return; }
  // only a deactivated LordOS app opens it (Photos, PDF Viewer…): the notice offers to activate it
  if (off.length && !list.some((o) => o.id !== 'editor')) { offerActivate(off[0], () => openEntry(e, ctx)); return; }
  if (isImage(e) && !apps.some((o) => o.id !== 'editor')) { ctx.quickLook(e); return; }    // no viewer: Quick Preview
  if (apps.length) apps[0].run();
  else if (isProgram(e) && ctx.say) ctx.say(ctx.t('files.programNoOpener', { name: e.name }));  // not TextEdit (#159)
  // a provider says why none opens it yet (a Windows machine whose LordOS tools are too old): that, else the general line
  else if (isForeignProgram(e) && ctx.say) ctx.say(openHintsFor(e)[0] || ctx.t('files.foreignProgramNoOpener', { name: e.name }));
  else ctx.quickLook(e);
}
