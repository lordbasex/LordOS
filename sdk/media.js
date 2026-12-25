// media.js — video, music, photos, screenshots, camera and recorder (lord.media, see docs/MEDIA.md).
//
// Decoding and encoding is done by lord-media, an isolated helper (no network or file access)
// that lord-server launches on demand; here we only request things by id and receive events.
//
//   const id = media.play('player', path, { loop: false });   // a player
//   <MediaView media={id} style={{ flex: 1 }} />              // where it's shown (C draws it)
//   const p = usePlayer(id);   // { info, pos, duration, playing, state, subs, stats }
//   media.control(id, 'seek', 30000)
//
// Errors (the `error` of a job result and of a player's state) are code lines such as
// "media.notAnImage": show them with errorText() (sdk/errors.js). 'crash' means lord-media died.
//
// Camera, microphone and screen ask for permission (requestPermission, the system prompt) and the
// server checks it again. While in use, the menu bar indicators light up.
import { createElement as h, useEffect, useRef, useState } from 'react';
import { View, Text, Image, MediaView, addListener } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { requestPermission, markDeviceUse } from './privacy.js';
import { t } from './i18n.js';
import { useTheme } from './theme.js';
import * as fs from './fs.js';
import { wm, pointerWorkArea } from './windows.js';
import { codeError } from './errors.js';
import { canMarkup } from './imageeditmodel.js';
import { androidIconArrived } from './androidicon.js';
import { waitFor } from './doc.js';
import { createThumbCache } from './thumbcache.js';
import { mergePlayers, touch, positionAt, seekTo, keyTarget, tileOrder } from './mprismodel.js';
import { useSettings } from './settings.js';
import { menuBarPrefs } from './menubarmodel.js';

const api = () => (typeof lord !== 'undefined' && lord.media) || null;
const listeners = new Map();          // id → Set(fn(type, data))
const pending = new Map();            // job id → resolve
export const thumbRev = createStore(0);   // goes up when a thumbnail arrives
// what useThumb knows (thumbcache.js): asked once per path and size, answers wake only the components that show them
const thumbs = createThumbCache({
  ask: (path, size) => media.thumb(path, size),
  onAny: () => thumbRev.set((v) => v + 1),
});

globalThis.__lordMedia = (id, type, data) => {
  if (type === 'job') {
    const done = pending.get(data && data.id);
    if (done) { pending.delete(data.id); done(data); }
    return;
  }
  if (type === 'thumb') { thumbs.arrived(data && data.src, data && data.thumb); return; }
  // an Android app's icon re-encoded by lord-media, or not (server/src/media/droidicon.c; sdk/androidicon.js)
  if (type === 'androidIcon') { androidIconArrived(data); return; }
  const set = listeners.get(id);
  if (set) for (const fn of [...set]) { try { fn(type, data); } catch (e) { console.error('media:', e?.message || e); } }
};

// Promise for a job (probe, thumbnails, editing, export…): resolves with the "job" event.
function job(fn) {
  return new Promise((resolve) => {
    let id = 0;
    try { id = fn(); } catch (e) { resolve({ ok: false, error: e?.message || String(e) }); return; }
    if (!id) { resolve({ ok: false, error: 'media.noHelper' }); return; }
    pending.set(id, resolve);
  });
}

// A refused request (a path outside the home or that no longer exists, a bad id) throws in C: here it is null, as with no
// helper, so an app that opens what a restored window remembered never takes the desktop down with it (0.8.8.10).
const call = (name, ...a) => {
  const m = api();
  if (!m) return null;
  try { return m[name](...a); } catch (e) { console.error(`media: ${name}: ${e?.message || e}`); return null; }
};
// The file a call writes, made off the interface's thread (fs.js intoNewFile), and call(file) with it. opts.started: to call it off
// while it waits, started.cancel().
const into = (path, opts, call) => {
  const { started, ...o } = opts || {};
  return fs.intoNewFile(path, 'media', (file) => call(file, o), started).catch((e) => { throw e.code === 'fs.exists' ? codeError('media.fileExists') : e; });
};
const intoJob = (path, opts, call) => into(path, opts, (file, o) => job(() => call(file, o))).catch((e) => ({ ok: false, error: e?.message || String(e) }));
// A capture of the screen keeps lord-server's reason (GitHub #219): a permission denied or restricted, a capture that
// failed, a protected window, … thrown with its code, so the app says what happened instead of "no permission".
const callOrThrow = (name, ...a) => {
  const m = api();
  if (!m) return null;
  return m[name](...a);
};

const opened = (name, app, path, ...rest) => fs.withOpenFile(path, (file) => { const id = call(name, app, file, ...rest); if (id) track(id); return id || null; })
  .catch((e) => { console.error(`media: ${name}: ${e?.message || e}`); return null; });

export const media = {
  available: () => !!api(),
  hwaccel: () => call('hwaccel') || 'none',
  on(id, fn) {
    if (!listeners.has(id)) listeners.set(id, new Set());
    listeners.get(id).add(fn);
    return () => { const s = listeners.get(id); if (s) { s.delete(fn); if (!s.size) listeners.delete(id); } };
  },
  // play (video, music, animated GIF): returns the id
  play(app, path, opts = {}) { const id = call('play', app, path, opts); if (id) track(id); return id; },
  // a network stream (lord-stream: cameras, IPTV, docs/MEDIA.md "Network streams"): a player like play()'s; throws on a
  // refused address. Desktop's own context only.
  stream(app, url, opts = {}) { const id = call('stream', app, url, opts); if (id) track(id); return id; },
  // the channels of an http(s) M3U list, read by lord-stream: { ok, items: [{ name, group, logo, url }] } or { ok: false, code }
  m3u(app, url) {
    return new Promise((resolve) => {
      let id = null;
      try { id = call('m3u', app, url); } catch (e) { resolve({ ok: false, code: e.code || 'media.streamAddress' }); return; }
      if (!id) { resolve({ ok: false, code: 'media.noStreamHelper' }); return; }
      const items = [];
      const timer = setTimeout(() => finish({ ok: items.length > 0, items, code: 'media.streamTimeout' }), 45000);
      const finish = (r) => { clearTimeout(timer); off(); media.close(id); resolve(r); };
      const off = media.on(id, (type, d) => {
        if (type === 'm3u') {
          if (!d.ok) { finish({ ok: false, code: d.code }); return; }
          items.push(...(d.items || []));
          if (!d.more) finish({ ok: true, items });
        } else if (type === 'closed') finish({ ok: items.length > 0, items, code: 'media.streamCannotOpen' });
      });
    });
  },
  control: (id, cmd, value) => !!call('control', id, cmd, value),
  close(id) { if (id) { untrack(id); call('close', id); listeners.delete(id); states.delete(id); } },
  view: (id, opts) => call('view', id, opts),
  info: (id) => call('info', id),
  // photos: id of a decoded image ("ready" event with { width, height, orientation, animated })
  image(app, path) { const id = call('image', app, path); if (id) track(id); return id; },
  // image() and play() of a file whose place the person chose, opened off the interface's thread: a promise of the id (null: it can't be)
  imageAsync: (app, path) => opened('image', app, path),
  playAsync: (app, path, opts = {}) => opened('play', app, path, { ...opts }),
  // thumbnail in ~/.cache/lordos/thumbs (path) or null while it's being made (thumbRev arrives)
  thumb: (path, size = 256) => { try { return call('thumb', path, size); } catch (e) { return null; } },
  probe: (path) => job(() => call('probe', path)).then((r) => (r.ok ? r.result : null)),
  waveform: (path, bars = 200) => job(() => call('waveform', path, bars)).then((r) => (r.ok ? r.result : null)),
  // a video frame or the audio cover art, in RGBA pixels for <Image pixels> (Quick Preview)
  poster: (path, maxSize = 512) => job(() => call('poster', path, maxSize)).then((r) => (r.ok ? call('take', r.id) : null)),
  edit: (app, path, out, opts) => intoJob(out, opts, (file, o) => call('edit', app, path, file, o)),
  transcode: (app, path, out, opts) => intoJob(out, opts, (file, o) => call('transcode', app, path, file, o)),
  // screenshots (with protected windows as the protected fill). rect: { x, y, width, height } (logical), display (its id),
  // until (wm.frameNode(id): the screen up to that window and nothing above it, the window alone) and also (with
  // until: wm.sheetNodes(id), that window's sheets painted over it). null: the permission prompt was answered no (or
  // there is no lord.media); anything lord-server refuses or can't do throws its code (media.denied.screen,
  // media.captureFailed, media.protectedWindow for a protected window asked for alone…).
  async screenshot(app, rect) {
    if (!(await requestPermission(app, 'screen'))) return null;
    return callOrThrow('screenshot', app, rect || {});
  },
  // radius (optional, image px): the corners outside a rounded rectangle become transparent (a window capture)
  crop: (id, x, y, w, hh, radius = 0) => call('crop', id, Math.round(x), Math.round(y), Math.round(w), Math.round(hh), Math.round(radius) || 0),
  // a few pixels of a screenshot or picture as RGBA bytes (Screenshots' magnifier and color picker), at most 64 × 64
  pixels: (id, x, y, w, hh) => call('pixels', id, Math.round(x), Math.round(y), Math.round(w), Math.round(hh)),
  // the text in a screenshot or picture (the confined lord-ocr helper, Tesseract), in these languages
  // ('eng+spa'): resolves with the text; rejects with code no-language when that data isn't installed
  async ocr(id, langs) {
    const r = call('ocr', id, langs);
    if (!r) return '';
    const d = await waitFor(r.sid, r.req);
    return d.text || '';
  },
  // the image editor (issue #30): each returns the id of a NEW picture, the source stays as it was
  resize: (id, w, hh) => call('resize', id, Math.round(w), Math.round(hh)),
  rotate: (id, quarterTurns) => call('rotate', id, Math.round(quarterTurns)),
  annotate: (base, ops, into) => call('annotate', base, ops, into || 0),
  saveImage: (id, path, opts = {}) => intoJob(path, opts, (file, o) => call('saveImage', id, file, o)),
  copyImage: (id) => job(() => call('copyImage', id)),
  async screenRecord(app, path, opts = {}) {
    if (!(await requestPermission(app, 'screen'))) return null;
    if (opts.mic && !(await requestPermission(app, 'microphone'))) opts = { ...opts, mic: false };
    const id = api() ? await into(path, opts, (file, o) => callOrThrow('screenRecord', app, file, o)) : null;
    if (id) track(id);
    if (id && opts.mic) trackDevice(id, app, 'microphone');
    return id;
  },
  async audioRecord(app, path, opts = {}) {
    if (!(await requestPermission(app, 'microphone'))) return null;
    const id = api() ? await into(path, opts, (file, o) => callOrThrow('audioRecord', app, file, o)) : null;
    if (id) track(id);
    if (id) trackDevice(id, app, 'microphone');
    return id;
  },
  stop: (id) => !!call('stop', id),
  cameras: () => call('cameras') || [],
  // A packaged app's live stream (docs/PACKAGED-APPS.md, "Live media"): what its companion hands over under `tag` shows in a <MediaView>.
  live(app, tag) { const id = call('live', app, tag); if (id) track(id); return id; },
  // The microphone of a live stream, for a call: asks for the permission, and lord-server checks it again.
  async liveMic(app, id, on) {
    if (on && !(await requestPermission(app, 'microphone'))) return false;
    return !!call('liveMic', id, on);
  },
  async camera(app, device, opts = {}) {
    if (!(await requestPermission(app, 'camera'))) return null;
    const id = call('camera', app, device, opts);
    if (id) track(id);
    if (id) trackDevice(id, app, 'camera');
    return id;
  },
  // true once the photo is asked for: its file is made first (what comes then is the "photo" event)
  photo: (id, path, mirror) => into(path, null, (file) => !!call('photo', id, file, !!mirror)).catch((e) => { console.error(`media: photo: ${e?.message || e}`); return false; }),
  async cameraRecord(id, app, path, opts = {}) {
    if (path && opts.mic !== false && !(await requestPermission(app, 'microphone'))) opts = { ...opts, mic: false };
    const ok = path ? await into(path, opts, (file, o) => !!call('cameraRecord', id, file, o)).catch((e) => { console.error(`media: cameraRecord: ${e?.message || e}`); return false; })
      : !!call('cameraRecord', id, null, opts);
    if (path && ok && opts.mic !== false) markDeviceUse(app, 'microphone', true);
    if (!path) markDeviceUse(app, 'microphone', false);
    return ok;
  },
  protectedCount: () => call('protectedCount') || 0,
};

// The markup editor (Screenshots' editor: crop, resize, redact, arrows, text…) on a picture file, from
// Photos and Files' Quick Preview. Only raster pictures lord-media decodes (imageeditmodel.js MARKUP_RE).
export function openMarkup(path) {
  if (!path || !canMarkup(path)) return null;
  // inside the work area of the display under the pointer (where Photos or Quick Preview was clicked), not centred
  // on the whole logical space, which put it across two displays (issue #252)
  const a = pointerWorkArea();
  const w = Math.max(320, Math.min(1100, a.w - 80)), h = Math.max(240, Math.min(740, a.h - 40));
  return wm.open('screenshots', { instance: `edit${Date.now().toString(36)}`, args: { path },
    frame: { x: a.x + Math.round((a.w - w) / 2), y: a.y + Math.max(0, Math.min(24, Math.round((a.h - h) / 2))), w, h } });
}

// Camera/microphone indicators while the source lives.
const devices = new Map();            // id → { app, kind }
function trackDevice(id, app, kind) {
  markDeviceUse(app, kind, true, kind === 'camera' ? id : null);   // the capture indicator previews a camera from its source
  devices.set(id, { app, kind });
  const off = media.on(id, (type, d) => {
    if (type === 'closed' || type === 'done' || (type === 'state' && (d.state === 'done' || d.state === 'failed'))) { untrack(id); off(); }
  });
}
function untrack(id) {
  const d = devices.get(id);
  if (d) { devices.delete(id); markDeviceUse(d.app, d.kind, false); }
}

// State of a player (or camera, or recording) for React. It is built here even if no
// component is watching it, so an app that remounts finds it just the same.
const EMPTY = { info: null, pos: 0, duration: 0, playing: false, state: 'loading', subs: [], stats: null, error: null, level: 0, ms: 0, closed: false };
const states = new Map();             // id → state
function reduce(s, type, d) {
  switch (type) {
    case 'info': return { ...s, info: d, duration: d.duration || s.duration };
    case 'pos': return { ...s, pos: d.pos, duration: d.duration || s.duration, playing: d.playing };
    case 'state': return { ...s, state: d.state, playing: d.state === 'playing' };
    case 'sub': return { ...s, subs: [...s.subs.filter((x) => x.end > d.start - 60000).slice(-200), d] };
    case 'stats': return { ...s, stats: d };
    case 'level': return { ...s, level: d.level / 1000, ms: d.ms };
    case 'error': return { ...s, error: d.message };
    case 'ready': return { ...s, info: d, state: 'ready' };
    case 'closed': return { ...s, closed: true, error: d.crashed ? 'crash' : s.error };
    case 'done': return { ...s, state: 'done', done: d };
    case 'photo': case 'video': return { ...s, [type]: d };
    default: return s;
  }
}
function track(id) {
  if (states.has(id)) return;
  states.set(id, EMPTY);
  media.on(id, (type, d) => states.set(id, reduce(states.get(id) || EMPTY, type, d)));
}

export function usePlayer(id) {
  const [, force] = useState(0);
  if (id) track(id);
  useEffect(() => (id ? media.on(id, () => force((n) => n + 1)) : undefined), [id]);
  return (id && states.get(id)) || EMPTY;
}
export const useMedia = usePlayer;

// mm:ss o h:mm:ss
export function mediaFormatTime(ms) {
  const s = Math.max(0, Math.floor((ms || 0) / 1000));
  const hh = Math.floor(s / 3600), mm = Math.floor((s % 3600) / 60), ss = s % 60;
  const p = (n) => String(n).padStart(2, '0');
  return hh ? `${hh}:${p(mm)}:${p(ss)}` : `${mm}:${p(ss)}`;
}

// Thumbnail of a file (image, video or cover art): path or null; updates itself.
export const thumbFor = (path, size = 256) => (path ? thumbs.get(path, size) : null);
export function useThumb(path, size = 256) {
  const [, wake] = useState(0);
  useEffect(() => thumbs.watch(path, () => wake((n) => n + 1)), [path]);
  useStore(thumbRev);
  return thumbFor(path, size);
}

// User folders (xdg-user-dirs; if missing, the English defaults).
export function userDirs() {
  let conf = '';
  try { conf = fs.read('.config/user-dirs.dirs'); } catch (e) { /* no xdg-user-dirs */ }
  const home = fs.home();
  const get = (key, def) => {
    const m = new RegExp(`^XDG_${key}_DIR="\\$HOME/([^"]+)"`, 'm').exec(conf);
    return `${home}/${m ? m[1] : def}`;
  };
  return { home, pictures: get('PICTURES', 'Pictures'), music: get('MUSIC', 'Music'), videos: get('VIDEOS', 'Videos'), desktop: get('DESKTOP', 'Desktop'),
    documents: get('DOCUMENTS', 'Documents'), downloads: get('DOWNLOAD', 'Downloads') };
}

// ---- what's playing now (Control Center and media keys) ----
// The playing app publishes { app, window, title, artist, album, cover, playing, pos, duration,
// toggle(), next(), prev(), stop() }; null when nothing is playing.
export const nowPlaying = createStore(null);
export const useNowPlaying = () => useStore(nowPlaying);

// The Linux players on the session bus (MPRIS, server/src/hw/mpris.c): lord-server sends the list as
// __lordHw('mpris') whenever it changes (sdk/hardware.jsx). Only the desktop has lord.mpris.
const mpris = () => (typeof lord !== 'undefined' && lord.mpris) || null;
export const linuxPlayers = createStore([]);
export const useLinuxPlayers = () => useStore(linuxPlayers);
export const linuxPlayersChanged = (list) => linuxPlayers.set(mergePlayers(linuxPlayers.get(), list, Date.now()));
try { const m = mpris(); if (m) linuxPlayersChanged(m.list()); } catch (e) { /* no session bus */ }

// When our own Player last started playing, to weigh it against the Linux players (sdk/mprismodel.js).
let ownActive = 0, ownPlaying = false;
nowPlaying.subscribe(() => {
  const playing = !!nowPlaying.get()?.playing;
  if (playing && !ownPlaying) ownActive = Date.now();
  ownPlaying = playing;
});

// A Linux player in the shape of nowPlaying, so the tile and the keys treat both alike. A control it
// can't do is null (its button is dimmed).
function linuxEntry(p) {
  const ctl = (cmd, ms) => {
    const m = mpris();
    if (m && m.control(p.name, cmd, ms || 0)) linuxPlayers.set(touch(linuxPlayers.get(), p.name, Date.now()));
  };
  const playing = p.status === 'playing';
  return {
    app: 'mpris', key: p.name, identity: p.identity, title: p.title, artist: p.artist, album: p.album, art: p.art,
    playing, pos: positionAt(p, Date.now()), duration: p.length,
    toggle: (playing ? p.canPause : p.canPlay || p.canPause) ? () => ctl('toggle') : null,
    next: p.canNext ? () => ctl('next') : null, prev: p.canPrev ? () => ctl('prev') : null,
    stop: p.canPause ? () => ctl('pause') : null,
    seek: p.canSeek ? (to) => { const v = seekTo(p, to); if (v != null) ctl('seek', v); } : null,
  };
}

function entryOf(x) {
  if (x.kind === 'own') return nowPlaying.get();
  const p = linuxPlayers.get().find((y) => y.name === x.name);
  return p ? linuxEntry(p) : null;
}

// Our Player while it plays, otherwise the Linux player that plays or was active last.
function keyEntry() {
  const target = keyTarget(nowPlaying.get(), ownActive, linuxPlayers.get());
  return target ? entryOf(target) : null;
}

// Media keys (evdev): they work even if the window is not in front (also with a Linux
// app focused: the compositor doesn't pass them on).
// What the media keys do (their entries are in sdk/shortcuts.js): nothing without something playing.
export const hasNowPlaying = () => !!keyEntry();
export const mediaToggle = () => keyEntry()?.toggle?.();
export const mediaNext = () => keyEntry()?.next?.();
export const mediaPrev = () => keyEntry()?.prev?.();
export const mediaStop = () => keyEntry()?.stop?.();

function Btn({ glyph, onClick, size = 16, color }) {
  return h(View, { onClick: onClick || undefined, style: { width: 28, height: 28, borderRadius: 14, alignItems: 'center', justifyContent: 'center', opacity: onClick ? 1 : 0.35 } },
    h(Text, { style: { fontSize: size, color } }, glyph));
}

function NowPlayingRow({ np, compact }) {
  const th = useTheme();
  const bar = useRef(null);
  const art = useThumb(np.art || null, 256);       // a Linux player's cover, through lord-media like any picture
  const cover = np.app === 'mpris' ? art : np.cover;
  const pct = np.duration ? Math.min(1, np.pos / np.duration) : 0;
  const size = compact ? 32 : 44;
  // a click on the bar of a player that can seek moves it there, within the track
  const seekAt = (e) => {
    if (!np.seek || !bar.current) return;
    const [lx, , w] = lord.getLayout(bar.current.id);
    if (w > 0) np.seek(Math.max(0, Math.min(1, (e.x - lx) / w)) * np.duration);
  };
  const sub = [np.artist, np.app === 'mpris' ? np.identity : ''].filter(Boolean).join(' · ');
  return h(View, { style: { gap: 8 } },
    h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: 10 } },
      h(View, { style: { width: size, height: size, borderRadius: 8, overflow: 'hidden', backgroundColor: th.control, alignItems: 'center', justifyContent: 'center' } },
        cover ? h(Image, { src: cover, style: { width: size, height: size, objectFit: 'cover' } }) : h(Text, { style: { fontSize: compact ? 16 : 20 } }, '♪')),
      h(View, { style: { flex: 1, gap: 2, overflow: 'hidden' } },
        h(Text, { style: { fontSize: 12, fontWeight: 600, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' } }, np.title || t('media.nowPlaying.unknown')),
        h(Text, { style: { fontSize: 11, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' } }, sub || t('media.nowPlaying.title'))),
      h(View, { style: { flexDirection: 'row', alignItems: 'center', direction: 'ltr' } },
        h(Btn, { glyph: '⏮', onClick: np.prev ? () => np.prev() : null, color: th.text }),
        h(Btn, { glyph: np.playing ? '⏸' : '▶', size: 18, onClick: np.toggle ? () => np.toggle() : null, color: th.text }),
        h(Btn, { glyph: '⏭', onClick: np.next ? () => np.next() : null, color: th.text }))),
    h(View, { ref: bar, onMouseDown: np.seek ? seekAt : undefined, style: { paddingTop: 3, paddingBottom: 3, marginTop: -3, marginBottom: -3, direction: 'ltr' } },
      h(View, { style: { height: 3, borderRadius: 2, backgroundColor: th.control } },
        h(View, { style: { width: `${Math.round(pct * 100)}%`, height: 3, borderRadius: 2, backgroundColor: th.accent } }))));
}

// Tile for a theme's Control Center: cover art, title, artist and controls, for our Player and the
// Linux players, the one the media keys reach first (at most TILE_MAX, sdk/mprismodel.js).
// Settings → Desktop & Dock → Control Center → Now Playing (menuBar.ccMedia, #295) hides it in every theme.
export function NowPlayingTile({ style }) {
  const [settingsNow] = useSettings();
  const shown = menuBarPrefs(settingsNow).ccMedia;
  const own = useNowPlaying();
  const players = useLinuxPlayers();
  const th = useTheme();
  const [, tick] = useState(0);
  // Position isn't signalled while a Linux player plays: read again when the tile opens, and the bars
  // move on every second while one plays
  useEffect(() => { try { mpris()?.refresh(); } catch (e) { /* no session bus */ } }, []);
  const anyPlaying = players.some((p) => p.status === 'playing');
  useEffect(() => {
    if (!anyPlaying) return undefined;
    const iv = setInterval(() => tick((n) => n + 1), 1000);
    return () => clearInterval(iv);
  }, [anyPlaying]);
  const rows = shown ? tileOrder(own, ownActive, players).map(entryOf).filter(Boolean) : [];
  if (!rows.length) return null;
  return h(View, { style: [{ padding: 12, borderRadius: 12, backgroundColor: th.hover, border: `1px solid ${th.separator}`, gap: 12 }, style] },
    rows.map((np, i) => h(NowPlayingRow, { key: np.key || 'own', np, compact: i > 0 })));
}

export { MediaView };

// The capture indicator's "Turn off for this app" (sdk/capturestatus.jsx): a native app's camera or microphone sources
// close now; its permission, turned off there too, keeps them from coming back.
export function closeDevicesOf(app, kind) {
  for (const [id, d] of [...devices]) if (d.app === app && d.kind === kind) media.close(id);
}
