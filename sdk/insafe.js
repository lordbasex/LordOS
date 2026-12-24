// insafe.js — what is inside a safe isn't written outside it (docs/ENCRYPTED-DISKS.md section 7, with the list of every place that
// writes a path, a name or a content). One rule, for all of them, and no list of names to keep right:
//
//   until a safe is opened, nothing changes. Once one has been open in this session, closed since or not,
//   a path is written only if it is there now and is not in a safe (lord.safe.outside), or is in that file already.
//
// So a link, another mount, a folder that is gone after the safe closed and a link that was deleted need no rule of their own:
// they aren't known to be outside. The cost: a path that can't be checked then (a disk that was unplugged, a network or cloud
// folder) isn't added to the settings by that session; the ones that were there stay.
//
//   namesSafe(v)       does a value (a path, a window's args, a list…) have a path that isn't known to be outside?
//   safeGate(first)    a function that gives a value without them, for one file: first, what the file has now
//   safeWasOpen()      has one been open? What is copied from then on stays in memory (clipboard.js)
// The rules are safemodel.js's. No other import: settings.js uses it for every save.
import { unknownPath, onlyKnown, pathTexts } from './safemodel.js';

export const safeWasOpen = () => { try { return !!lord.safe?.wasOpen?.(); } catch (e) { return false; } };
// each path is asked once for a whole value: the settings have the same ones again and again. No answer: not known
const asker = () => { const said = new Map(); return (p) => { let r = said.get(p); if (r === undefined) { try { r = lord.safe.outside(p) === true; } catch (e) { r = false; } said.set(p, r); } return r; }; };
export const namesSafe = (v) => safeWasOpen() && unknownPath(v, asker());
export function safeGate(first) {
  let kept = pathTexts(first);
  return (v) => {
    const out = safeWasOpen() ? onlyKnown(v, asker(), kept) : v;
    kept = pathTexts(out);
    return out;
  };
}
