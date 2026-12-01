// profilexport.js — the Terminal's profiles as a file to give away and to take in (Preferences: Export all, Export the
// profiles with a tag, Export selected; Import). Pure; server/tests/terminal_profilexport_test.mjs.
//
//   { "format": "lordos-terminal-profiles", "version": 1, "profiles": [ … ], "schemes": { id: scheme } }
//
// A profile goes out field by field from the list below, so nothing else a profile may come to hold leaves with it; a
// profile holds no secret (no password, no key: only a key file's path, inside its command). The schemes are the
// imported or own ones those profiles use.
//
// A file read is untrusted: every field is checked against the same shapes and limits (cleanProfile), unknown fields
// are dropped, a file over the limits is refused whole, and a newer version is refused rather than half-read. What an
// imported profile types by itself when opened is for the import panel to show (commandCount).
import { DEFAULT_PROFILE } from './profiledefaults.js';
import { parseTags, tagsText, PROGRAM_EXIT } from './profilefields.js';
import { TRIGGER_ACTIONS } from './triggers.js';
import { knownKeyAction, activeKey } from './keydefaults.js';
import { parseRule, ruleScore } from './autorules.js';

export const FORMAT = 'lordos-terminal-profiles';
export const VERSION = 1;
export const LIMITS = { bytes: 4 << 20, profiles: 1000, schemes: 200, triggers: 200, keys: 500, forwards: 50, tags: 32, text: 4000 };

const fail = (code) => Object.assign(new Error(code), { code });
const noCtl = (s, keepNl = false) => String(s).replace(keepNl ? /[\x00-\x08\x0b\x0c\x0e-\x1f\x7f]/g : /[\x00-\x1f\x7f]/g, '');
const str = (v, max, d = '', keepNl = false) => (typeof v === 'string' ? noCtl(v, keepNl).slice(0, max) : d);
const num = (v, lo, hi, d) => (typeof v === 'number' && Number.isFinite(v) ? Math.max(lo, Math.min(hi, v)) : d);
const int = (v, lo, hi, d) => Math.round(num(v, lo, hi, d));
const bool = (v, d) => (typeof v === 'boolean' ? v : d);
const one = (v, list, d) => (list.includes(v) ? v : d);
const HEX = /^#[0-9a-fA-F]{6}([0-9a-fA-F]{2})?$/;
const color = (v, d) => (typeof v === 'string' && HEX.test(v) ? v : d);
const ID = /^[A-Za-z0-9_-]{1,64}$/;

// a color scheme (a profile's own, or an imported one), or null when it isn't one
export function cleanScheme(s) {
  if (!s || typeof s !== 'object' || !Array.isArray(s.ansi) || s.ansi.length !== 16 || !s.ansi.every((c) => typeof c === 'string' && HEX.test(c))) return null;
  if (!HEX.test(s.fg) || !HEX.test(s.bg)) return null;
  const out = { name: str(s.name, 100, ''), fg: s.fg, bg: s.bg, cursor: color(s.cursor, s.fg), cursorText: color(s.cursorText, s.bg),
    selection: color(s.selection, '#3a5a8c'), selectionText: color(s.selectionText, '#ffffff'), ansi: [...s.ansi] };
  for (const k of ['link', 'guide', 'bold']) if (typeof s[k] === 'string' && HEX.test(s[k])) out[k] = s[k];
  return out;
}

const ACTIONS = TRIGGER_ACTIONS.map((a) => a.id);
const cleanTrigger = (x) => (x && typeof x === 'object' && typeof x.regex === 'string' && x.regex && ACTIONS.includes(x.action)
  ? { regex: str(x.regex, 1000), action: x.action, param: str(x.param, 2000, ''), ...(x.enabled === false ? { enabled: false } : {}) } : null);
// (an action this version doesn't know is dropped: it can't be said what it would do)
const cleanKey = (x) => (x && typeof x === 'object' && typeof x.combo === 'string' && x.combo && knownKeyAction(x.action)
  ? { combo: str(x.combo, 64), action: str(x.action, 64), param: str(x.param, 2000, '') } : null);
// a forward as forwards.js's cleanForward takes it (that file needs the running Terminal, so the rule is repeated here)
const FWD_HOST = /^[A-Za-z0-9._:-]{1,253}$/;
function cleanForward(f) {
  const host = String(f?.host || '').trim() || 'localhost';
  const port = Number(f?.port), local = f?.local === '' || f?.local == null ? 0 : Number(f.local);
  if (!FWD_HOST.test(host) || !Number.isInteger(port) || port < 1 || port > 65535) return null;
  if (!Number.isInteger(local) || (local !== 0 && (local < 1024 || local > 65535))) return null;
  return { host, port, want: local };
}
const cleanFwd = (x) => (x && typeof x === 'object' && cleanForward(x)
  ? { host: str(x.host, 255, 'localhost') || 'localhost', port: String(Number(x.port)), local: x.local === '' || x.local == null ? '' : String(Number(x.local)), enabled: x.enabled !== false } : null);
const list = (v, max, fn) => (Array.isArray(v) ? v.slice(0, max * 4).map(fn).filter(Boolean).slice(0, max) : []);

// One profile with every field of the right kind and inside its limits; anything else it carried is gone. null: not a
// profile at all. The fields are DEFAULT_PROFILE's.
export function cleanProfile(p) {
  if (!p || typeof p !== 'object' || Array.isArray(p)) return null;
  const D = DEFAULT_PROFILE;
  const custom = p.colors === 'custom' ? cleanScheme(p.custom) : null;
  return {
    id: typeof p.id === 'string' && ID.test(p.id) ? p.id : '',
    name: str(p.name, 200),
    colors: p.colors === 'custom' ? (custom ? 'custom' : D.colors) : (typeof p.colors === 'string' && ID.test(p.colors) ? p.colors : D.colors),
    custom,
    fontSize: num(p.fontSize, 6, 72, D.fontSize), lineSpacing: num(p.lineSpacing, 0.5, 3, D.lineSpacing), padding: int(p.padding, 0, 64, D.padding),
    cursorStyle: one(p.cursorStyle, ['block', 'underline', 'beam'], D.cursorStyle),
    cursorBlink: bool(p.cursorBlink, D.cursorBlink), cursorGuide: bool(p.cursorGuide, D.cursorGuide), boldBright: bool(p.boldBright, D.boldBright),
    useBoldFont: bool(p.useBoldFont, D.useBoldFont), useItalic: bool(p.useItalic, D.useItalic), blinkText: bool(p.blinkText, D.blinkText),
    minimumContrast: num(p.minimumContrast, 0, 1, D.minimumContrast), transparency: num(p.transparency, 0, 1, D.transparency),
    blur: bool(p.blur, D.blur), dimInactive: bool(p.dimInactive, D.dimInactive), statusBar: bool(p.statusBar, D.statusBar),
    scrollback: int(p.scrollback, 0, 1000000, D.scrollback),
    mouseReporting: bool(p.mouseReporting, D.mouseReporting), copyOnSelect: bool(p.copyOnSelect, D.copyOnSelect),
    alternateScroll: bool(p.alternateScroll, D.alternateScroll), altSendsEscape: bool(p.altSendsEscape, D.altSendsEscape),
    wordChars: str(p.wordChars, 64, D.wordChars),
    workingDir: one(p.workingDir, ['home', 'reuse', 'custom'], D.workingDir), customDir: str(p.customDir, 1024),
    badge: str(p.badge, 200), confirmClose: bool(p.confirmClose, D.confirmClose), programExit: one(p.programExit, PROGRAM_EXIT, D.programExit),
    bell: one(p.bell, ['visual', 'none'], D.bell),
    triggers: list(p.triggers, LIMITS.triggers, cleanTrigger),
    tabColor: color(p.tabColor, ''), rules: str(p.rules, LIMITS.text, '', true),
    font: str(p.font, 200), nonAsciiFont: str(p.nonAsciiFont, 200), ligatures: bool(p.ligatures, D.ligatures), bidi: bool(p.bidi, D.bidi),
    keyMap: list(p.keyMap, LIMITS.keys, cleanKey),
    initialText: str(p.initialText, LIMITS.text, '', true),
    startMode: one(p.startMode, ['command', 'form'], 'command'),
    columns: int(p.columns, 0, 1000, 0), rows: int(p.rows, 0, 500, 0),
    itermGuid: str(p.itermGuid, 64),
    tags: parseTags(tagsText(Array.isArray(p.tags) ? p.tags.slice(0, LIMITS.tags * 4) : [])).slice(0, LIMITS.tags),
    forwards: list(p.forwards, LIMITS.forwards, cleanFwd),
  };
}

const tagsOf = (p) => (Array.isArray(p?.tags) ? p.tags.filter((x) => typeof x === 'string' && x.trim()) : []);
// the ids of the profiles with a tag (ignoring case, as the list groups them)
export const idsWithTag = (profiles, tag) => (profiles || []).filter((p) => tagsOf(p).some((x) => x.toLowerCase() === String(tag).toLowerCase())).map((p) => p.id);

// cfg: the Terminal's settings (profiles, schemes); ids: which profiles (null: all) → the file's object
export function exportDoc(cfg, ids = null) {
  const want = ids ? new Set(ids) : null;
  const profiles = (cfg?.profiles || []).filter((p) => p && (!want || want.has(p.id))).map(cleanProfile).filter(Boolean);
  const schemes = {};
  for (const p of profiles) {
    const sc = p.colors !== 'custom' ? cleanScheme((cfg?.schemes || {})[p.colors]) : null;
    if (sc) schemes[p.colors] = sc;
  }
  return { format: FORMAT, version: VERSION, profiles, schemes };
}
export const serializeExport = (doc) => `${JSON.stringify(doc, null, 1)}\n`;
// "terminal-profiles.json", or with the tag in it when it makes a plain file name
export function exportName(tag) {
  const s = String(tag || '').toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '').slice(0, 40);
  return s ? `terminal-profiles-${s}.json` : 'terminal-profiles.json';
}

export const isExport = (o) => !!o && typeof o === 'object' && !Array.isArray(o) && o.format === FORMAT;

// The file's text → { profiles, schemes: [{ id, …scheme }], dropped (entries that were not profiles) }; throws
// { code: 'profiles.tooBig' | 'profiles.corrupt' | 'profiles.newer' | 'profiles.tooMany' | 'profiles.empty' }
export function readExport(text) {
  if (typeof text !== 'string' || text.length > LIMITS.bytes) throw fail('profiles.tooBig');
  let o;
  try { o = JSON.parse(text); } catch (e) { throw fail('profiles.corrupt'); }
  if (!isExport(o)) throw fail('profiles.corrupt');
  if (typeof o.version !== 'number' || !Number.isInteger(o.version) || o.version < 1) throw fail('profiles.corrupt');
  if (o.version > VERSION) throw fail('profiles.newer');
  if (!Array.isArray(o.profiles)) throw fail('profiles.corrupt');
  if (o.profiles.length > LIMITS.profiles) throw fail('profiles.tooMany');
  const profiles = o.profiles.map(cleanProfile).filter(Boolean);
  if (!profiles.length) throw fail('profiles.empty');
  const schemes = [];
  if (o.schemes && typeof o.schemes === 'object' && !Array.isArray(o.schemes)) {
    for (const [id, sc] of Object.entries(o.schemes).slice(0, LIMITS.schemes)) {
      const c = ID.test(id) ? cleanScheme(sc) : null;
      if (c) schemes.push({ ...c, id });
    }
  }
  return { profiles, schemes, dropped: o.profiles.length - profiles.length };
}

// how many of them type a command into the shell when opened
export const commandCount = (profiles) => (profiles || []).filter((p) => String(p?.initialText || '').trim()).length;

const lower = (s) => String(s || '').trim().toLowerCase();
// For each incoming profile, the profile already here that it is: the same id, the same iTerm2 profile, or the same
// name (ignoring case). → [existing id | null] by index
export function conflictsOf(existing, incoming) {
  return (incoming || []).map((np) => {
    const hit = (existing || []).find((x) => (np.id && x.id === np.id) || (np.itermGuid && x.itermGuid === np.itermGuid))
      || (lower(np.name) ? (existing || []).find((x) => lower(x.name) === lower(np.name)) : null);
    return hit ? hit.id : null;
  });
}

// "name", "name (2)", "name (3)"…: the first one no profile has
export function freeName(name, taken) {
  const have = new Set([...taken].map(lower));
  const base = String(name || '').replace(/\s*\(\d+\)$/, '') || String(name || '');
  if (!have.has(lower(name))) return name;
  for (let i = 2; i < 10000; i++) { const c = `${base} (${i})`.slice(0, 200); if (!have.has(lower(c))) return c; }
  return name;
}

// The incoming profiles put into the list.
//   mode: what to do with one that is already here: 'skip' | 'replace' | 'both' (kept beside it, renamed)
//   pick: { incoming index: false } leaves that one out; newId(): a fresh profile id; types(p): whether it types into
//   the shell by itself (such a profile never replaces the default one: it comes in beside it)
// → { profiles, added, replaced, skipped, first (the id of the first one taken in) }
export function mergeImport(existing, defaultProfile, incoming, { mode = 'both', pick = null, newId, types = () => false } = {}) {
  const profiles = [...(existing || [])];
  const hits = conflictsOf(profiles, incoming);
  let added = 0, replaced = 0, skipped = 0, first = null, seq = 0;
  const fresh = () => { let id; do { id = `${newId()}${seq ? `x${seq}` : ''}`; seq++; } while (profiles.some((x) => x.id === id)); return id; };
  (incoming || []).forEach((np, k) => {
    if (pick && pick[k] === false) return;
    const hit = hits[k];
    const i = hit ? profiles.findIndex((x) => x.id === hit) : -1;
    if (i >= 0 && mode === 'skip') { skipped++; return; }
    if (i >= 0 && mode === 'replace' && !(types(np) && profiles[i].id === defaultProfile)) {
      profiles[i] = { ...np, id: profiles[i].id };
      replaced++;
      first = first || profiles[i].id;
      return;
    }
    const id = np.id && !profiles.some((x) => x.id === np.id) ? np.id : fresh();
    const name = i >= 0 ? freeName(np.name, profiles.map((x) => x.name)) : np.name;
    profiles.push({ ...np, id, name });
    added++;
    first = first || id;
  });
  return { profiles, added, replaced, skipped, first };
}

// ---- what an imported profile does by itself ----
//
// A profile is not only a look. Its start text is typed when a tab opens with it; its 'send' triggers type into the
// shell when a line matches; its key mappings can type text on a key; its forwards open local ports when its ssh
// connects. And its rules (automatic profile switching, state.js autoProfile) put it on a session by themselves, when
// the user, the host or the folder matches: the session then runs that profile's triggers, key mappings and forwards
// (not its start text, which is typed only when a tab opens). So a file's profile with a rule that matches everything
// and a trigger that sends text would type into every session without ever being opened.
//
// Hence, on import: a rule that matches everything is never taken; the rules of a profile that types or sends text are
// left out unless the person asks to keep them; and whatever stays is counted and shown before anything comes in.

export { activeKey };
export const typingKey = activeKey;                  // (its old name)
// A trigger's actions that only show or mark something in its own tab. Every other one (send types into the shell,
// attention brings the window to the front), and any added later, is active.
export const INERT_TRIGGER_ACTIONS = new Set(['bell', 'highlight', 'mark', 'stop', 'capture', 'notify', 'title']);
export const activeTrigger = (x) => !!x && x.enabled !== false && !INERT_TRIGGER_ACTIONS.has(x.action);
export const ruleLines = (rules) => String(rules || '').split('\n').map((r) => r.trim()).filter(Boolean);

const WILD = /^[*?]*$/;
const PROBE_NAMES = ['zq7probe', 'a', 'srv-01.example.net', 'x_y'];
const PROBE_HOME = '/home/zq7home';
// where sessions usually are: the folder a new tab starts in and its like, and folders some levels down
const START_PATHS = (home) => [home, '/'];
const OTHER_STARTS = [PROBE_HOME, '/home/zq7other', '/root', '/tmp'];
const DEEP_PATHS = (home) => ['/zq7probe/deep/er', '/srv/www', '/var/lib/zq7/probe', `${home}/zq7probe/deep/er`, `${home}/zq7probe/src`];

// Whether a rule from a file would put its profile on sessions the person never chose it for. here: this computer
// { home, user, host } (made-up ones when not given). The rule is read by autorules.js, as autoProfile reads it.
//   1. by its shape: every part it has is only wildcards (and, in a path, slashes and a leading ~)
//   2. by what it matches: a new tab here (this user, this computer, the home folder), any folder inside the home
//      folder or every folder below it for this user here; or, for any user and host, the home folder or '/', or two
//      of another home, a second one, '/root' and '/tmp'; or every folder further down
// A rule the Terminal can't read at all never matches, and is not one.
export function ruleMatchesAll(rule, here = {}) {
  let r;
  try { r = parseRule(rule); } catch (e) { return false; }
  if (!r || (!r.u && !r.h && !r.path)) return false;
  const home = typeof here.home === 'string' && here.home.startsWith('/') ? here.home.replace(/\/+$/, '') || '/' : PROBE_HOME;
  const user = here.user || 'zq7user', host = here.host || 'zq7host';
  // 1. the shape
  const wild = (x) => x == null || WILD.test(x);
  const wildPath = (x) => x == null || /^~?[*?/]*$/.test(x);
  if (wild(r.u) && wild(r.h) && wildPath(r.path)) return true;
  // 2. what it matches (the same scoring the switch uses)
  const fits = (ctx) => ruleScore(rule, { home, ...ctx }) > 0;
  if (fits({ user, host, cwd: home })) return true;                         // a new tab on this computer
  // the same person on this computer a step or more into the home folder: any child of it, or every folder below it
  // (a rule may name this user or this host and still be one that is on for most sessions opened here)
  const local = (cwd) => fits({ user, host, cwd });
  if (r.path) {
    const deep = DEEP_PATHS(home);
    if (local(`${home}/zq7child`) || deep.every(local) || deep.filter((x) => x.startsWith(`${home}/`)).every(local)) return true;
  }
  const anyone = (cwd) => PROBE_NAMES.every((u) => PROBE_NAMES.every((h) => fits({ user: u, host: h, cwd })));
  if (r.path && START_PATHS(home).some(anyone)) return true;                // the home folder or '/', whoever and wherever
  if (r.path && OTHER_STARTS.filter(anyone).length >= 2) return true;       // homes in general (/home/*), top folders (/*)
  if (r.path ? DEEP_PATHS(home).every(anyone) || DEEP_PATHS(home).filter((x) => x.startsWith(`${home}/`)).every(anyone) : anyone(home)) return true;
  return false;
}

// What a profile does by itself: { types (its start text), sends (triggers that act: activeTrigger), keys (key mappings
// that act: activeKey), forwards (enabled ones), rules: [its rules], active (any of the first three) }
export function profileActs(p) {
  const types = String(p?.initialText || '').trim();
  const sends = (p?.triggers || []).filter(activeTrigger).length;
  const keys = (p?.keyMap || []).filter(activeKey).length;
  const forwards = (p?.forwards || []).filter((x) => x && x.enabled !== false).length;
  return { types, sends, keys, forwards, rules: ruleLines(p?.rules), active: !!types || sends > 0 || keys > 0 };
}

// An imported profile as it may come in: { profile, refused: [rules that match everything, never taken],
// dropped: [rules left out because the profile types or sends text] }. keepRules: the person asked to keep those.
export function importGuard(p, { keepRules = false, here = {} } = {}) {
  const acts = profileActs(p);
  const refused = acts.rules.filter((r) => ruleMatchesAll(r, here));
  let rules = acts.rules.filter((r) => !ruleMatchesAll(r, here));
  let dropped = [];
  if (acts.active && !keepRules) { dropped = rules; rules = []; }
  return { profile: { ...p, rules: rules.join('\n') }, refused, dropped };
}

// The import panel's summary over the profiles to take in: how many turn themselves on by a rule, type a command when
// opened, send text from a trigger or a key, and open port forwards
export function importSummary(profiles, opts = {}) {
  const out = { switches: 0, runs: 0, sends: 0, keys: 0, forwards: 0, refused: 0, dropped: 0 };
  for (const p of profiles || []) {
    const g = importGuard(p, opts), a = profileActs(g.profile);
    if (a.rules.length) out.switches++;
    if (a.types) out.runs++;
    if (a.sends) out.sends++;
    if (a.keys) out.keys++;
    if (a.forwards) out.forwards++;
    if (g.refused.length) out.refused++;
    if (g.dropped.length) out.dropped++;
  }
  return out;
}
