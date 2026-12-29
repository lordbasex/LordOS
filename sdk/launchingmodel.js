// launchingmodel.js — which apps are being opened: started from LordOS, no window yet (GitHub #484). Pure; the store and
// its clock are in launching.js, and the Dock draws it (dock.js useDockEntries: entry.opening).
//
// A map is { launcher id: when it was started (ms) }, with the launcher's ids ("desktop:chromium", "flatpak:org.x.Y",
// "web:mail"). It ends with the app's first window. A window that names no installed app ("linux:…": its app_id isn't its
// .desktop's) ends the oldest one, as nothing else tells whose it is. An app that never opens a window (it only has a tray
// icon, it closed, it refused) stops being shown after OPENING_MS: a cold start from a hard disk takes 10 to 20 s, and 36 s were
// measured with a slow one (120 reads a second).
export const OPENING_MS = 60000;
const LINUX = /^(desktop|flatpak|web):/;
const UNNAMED = /^linux:/;

// open: the launcher ids that have a window already. One that has is only brought forward or opens one more: not shown.
export function openingBegin(map, id, open, now) {
  if (!LINUX.test(String(id)) || open.includes(id)) return map;
  return { ...map, [id]: now };
}

// fresh: the launcher ids of the windows that have just opened (one per window); open: of every window now.
export function openingSettle(map, { fresh = [], open = [], now }) {
  const next = {};
  for (const [id, at] of Object.entries(map)) if (!open.includes(id) && now >= at && now - at < OPENING_MS) next[id] = at;
  for (const id of fresh) {
    if (!UNNAMED.test(id)) continue;
    const oldest = Object.keys(next).sort((a, b) => next[a] - next[b])[0];
    if (oldest) delete next[oldest];
  }
  const same = Object.keys(next).length === Object.keys(map).length;
  return same ? map : next;
}

// ms until the next one is given up, or null
export function openingWait(map, now) {
  const at = Object.values(map);
  return at.length ? Math.max(0, Math.min(...at) + OPENING_MS - now) : null;
}
