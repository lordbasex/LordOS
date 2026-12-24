// desk.js — what the person was shown, and the only way to act on it (docs/PASSWORDS-BROWSER.md, "An approval covers what
// was on the screen"). Pure: no browser API.
//
// Every surface that can lead to something (the menu in a page, the toolbar's popup) gets a sheet: a frozen picture of what
// it shows, with a random number, and behind each of its buttons the exact action, kept here. A press says "sheet so-and-so,
// button such-and-such" and nothing more, so it can't mean anything that wasn't there. A sheet is good for one press; a new
// one for the same surface, or any change in what it was made from, makes it worthless.
const deepFreeze = (o) => { if (o && typeof o === 'object' && !Object.isFrozen(o)) { Object.freeze(o); Object.values(o).forEach(deepFreeze); } return o; };

export function desk({ now = Date.now, id = () => crypto.randomUUID(), life = 60_000 } = {}) {
  const sheets = new Map();        // surface → { id, screen, acts, tab }
  const typed = new Map();         // tab → a login typed in a page, waiting for "Save?": { id, origin, user, password, … }
  const next = new Map();          // tab → one typed while the popup was showing another
  const picked = new Map();        // tab → a login picked in a page, to be asked about in the popup
  const popups = new Set();        // tabs with the popup open

  const popup = (tab) => `popup:${tab}`;
  const fresh = (map, tab) => {
    const e = map.get(tab);
    if (e && now() - e.at > life && !popups.has(tab)) { map.delete(tab); return null; }
    return e || null;
  };
  const spoil = (tab) => { sheets.delete(popup(tab)); };

  return {
    // screen: what is drawn; acts: button → action. The screen handed back carries the sheet's number.
    show(surface, screen, acts) {
      const sheet = deepFreeze({ id: id(), at: now(), screen, acts });
      sheets.set(surface, sheet);
      return { sheet: sheet.id, ...screen };
    },
    // The action behind that button of that sheet, once; null when it isn't the one on the screen any more.
    take(surface, sheet, button) {
      const s = sheets.get(surface);
      sheets.delete(surface);
      if (!s || typeof sheet !== 'string' || s.id !== sheet || typeof button !== 'string' || !Object.hasOwn(s.acts, button)) return null;
      return s.acts[button];
    },
    popup,

    type(tab, entry) {
      const e = deepFreeze({ ...entry, id: id(), at: now() });
      // what is being looked at isn't changed under the person's eyes: the new one waits its turn
      if (popups.has(tab) && typed.has(tab)) { next.set(tab, e); return; }
      typed.set(tab, e);
      spoil(tab);
    },
    typed: (tab) => fresh(typed, tab),
    settled(tab, entry) {                                   // answered: only that one
      if (typed.get(tab) !== entry) return;
      typed.delete(tab); spoil(tab);
      if (next.has(tab)) { typed.set(tab, next.get(tab)); next.delete(tab); }
    },

    pick(tab, what) { picked.set(tab, deepFreeze({ ...what, at: now() })); spoil(tab); },
    // the question a pick makes is asked once
    asked(tab) { const p = fresh(picked, tab); picked.delete(tab); return p; },
    waiting: (tab) => !!(fresh(typed, tab) || fresh(picked, tab)),

    opened(tab) { popups.add(tab); },
    closed(tab) {
      popups.delete(tab); spoil(tab);
      if (next.has(tab)) { typed.set(tab, next.get(tab)); next.delete(tab); }
    },
    forget(tab) { for (const m of [typed, next, picked]) m.delete(tab); popups.delete(tab); for (const k of [...sheets.keys()]) if (k === popup(tab) || k.startsWith(`page:${tab}:`)) sheets.delete(k); },
  };
}
