// insafe.js — what is inside a safe isn't written outside it (docs/ENCRYPTED-DISKS.md section 7, with the list of every place that
// writes a path, a name or a content). One question and one filter, for all of them:
//   namesSafe(v)       does a value (a text, a window's args, a list…) name a folder a safe has had in this session?
//   withoutSafes(v)    the same value without what does
//   safeWasOpen()      has one been open in this session? What is copied from then on stays in memory (clipboard.js): a window
//                      can go on showing what it read after the safe closed
// The folders are lord-server's (lord.safe.folders): every one a safe has opened on since the session began, closed or not, and
// every other way it was reached by, so a save that comes after it closed says nothing either, and a change of style (a new
// JavaScript context) forgets nothing. A path that gets there by a link is asked of it too (lord.safe.leads): the text doesn't
// tell. The rules are safemodel.js's. No other import: settings.js uses it for every save.
import { namesAny, withoutNames } from './safemodel.js';

const folders = () => { try { const f = lord.safe?.folders?.(); return Array.isArray(f) ? f.map((x) => x.path) : []; } catch (e) { return []; } };
const leads = (path) => { try { return !!lord.safe.leads?.(path); } catch (e) { return false; } };
// each path is asked once for a whole value (the settings have the same ones again and again)
const asker = () => { const said = new Map(); return (p) => { let r = said.get(p); if (r === undefined) said.set(p, r = leads(p)); return r; }; };
export const namesSafe = (v) => { const f = folders(); return f.length > 0 && namesAny(f, v, asker()); };
export const withoutSafes = (v) => { const f = folders(); return f.length ? withoutNames(f, v, asker()) : v; };
export const safeWasOpen = () => folders().length > 0;
