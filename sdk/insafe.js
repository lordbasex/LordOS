// insafe.js — what is inside a safe isn't written outside it (docs/ENCRYPTED-DISKS.md section 7, with the list of every place that
// writes a path, a name or a content). One question and one filter, for all of them:
//   namesSafe(v)       does a value (a text, a window's args, a list…) name a folder a safe has had in this session?
//   withoutSafes(v)    the same value without what does
//   safeIsOpen()       is one open now? (what is copied then stays in memory: clipboard.js)
// The folders are lord-server's (lord.safe.folders): every one a safe has opened on since the session began, closed or not, so a
// window, a list or a save that comes after the safe closed says nothing either, and a change of style (a new JavaScript
// context) forgets nothing. The rules are safemodel.js's. No other import: settings.js uses it for every save.
import { namesAny, withoutNames } from './safemodel.js';

const folders = () => { try { const f = lord.safe?.folders?.(); return Array.isArray(f) ? f : []; } catch (e) { return []; } };
export const namesSafe = (v) => { const f = folders(); return f.length > 0 && namesAny(f.map((x) => x.path), v); };
export const withoutSafes = (v) => { const f = folders(); return f.length ? withoutNames(f.map((x) => x.path), v) : v; };
export const safeIsOpen = () => folders().some((x) => x.open);
