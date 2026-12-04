// handspagemodel.js — Settings → Artificial intelligence → Hands, its pure part (2026-12-04; node-tested by
// server/tests/hands_page_model_test.mjs). Hands' settings are one short page per entry of its own column
// (HandsPage.jsx), each a place of the AI section (subpage.js): "hands/claude", "hands/alma", "hands/other",
// "hands/installed", "hands/available", "hands/settings", "hands/audit". A bare "hands" (the Hands card, an older link)
// is turned into one of them where it is opened, never stored: the mouse's Back would otherwise walk into it again.

// The column, in its order: [group, pages]. A group's title is a text key, null for the agents' own names.
export const HANDS_NAV = Object.freeze([
  ['agents', Object.freeze(['claude', 'alma', 'other'])],
  ['skills', Object.freeze(['installed', 'available'])],
  ['general', Object.freeze(['settings', 'audit'])],
]);
export const HANDS_PAGES = Object.freeze(HANDS_NAV.flatMap(([, pages]) => pages));
// the pages that are a placeholder today (docs/HANDS.md "Skills"): a real page replaces each without touching the column
export const HANDS_SOON = Object.freeze(['installed', 'available']);
// what each page is called: a text key (the agents' names and the trail's title are the ones the page always had)
export const HANDS_LABEL = Object.freeze({
  claude: 'hands.settings.agentClaude', alma: 'hands.settings.agentAlma', other: 'hands.settings.agentOther',
  installed: 'settings.aiStore.filter.installed', available: 'hands.nav.available',
  settings: 'store.sub.settings', audit: 'hands.settings.auditTitle',
});
export const HANDS_GROUP = Object.freeze({ agents: 'hands.nav.agents', skills: 'hands.nav.skills', general: 'settings.section.general' });

export const isHandsPlace = (sub) => sub === 'hands' || (typeof sub === 'string' && sub.startsWith('hands/'));
// the page a place names, or null (a bare "hands", an unknown page, another place)
export const handsPageOf = (sub) => { const p = typeof sub === 'string' && sub.startsWith('hands/') ? sub.slice(6) : ''; return HANDS_PAGES.includes(p) ? p : null; };
export const handsPlace = (page) => `hands/${HANDS_PAGES.includes(page) ? page : 'settings'}`;

// the agents connected now, by kind (lord-server's own word for each connection: 'claude', 'other'; Alma is never a
// connection): only those the person let in
export function handsConnected(status) {
  const out = { claude: 0, other: 0 };
  for (const c of (status && Array.isArray(status.clients) ? status.clients : [])) {
    if (!c || c.state !== 'granted') continue;
    if (c.kind === 'claude') out.claude++; else if (c.kind !== 'alma') out.other++;
  }
  return out;
}
// the connections a page lists: Claude Code's own, or every other program's (whatever is not free: one that waits for
// the person's answer or was denied is shown too, as the one list did)
export const handsClientsOf = (status, kind) => (status && Array.isArray(status.clients) ? status.clients : [])
  .filter((c) => c && c.state !== 'free' && (kind === 'claude' ? c.kind === 'claude' : c.kind !== 'claude' && c.kind !== 'alma'));

// The page a bare "hands" opens: General → Settings while Hands is paused (the notice with Resume is first there);
// else the page chosen last while this Settings window is open; else the agent that is connected (Claude Code, or the
// other program when only one of those is); else General → Settings.
export function handsDefaultPage(status, { paused = false, last = null } = {}) {
  if (paused) return 'settings';
  if (HANDS_PAGES.includes(last)) return last;
  const n = handsConnected(status);
  return n.claude ? 'claude' : n.other ? 'other' : 'settings';
}
// the place for what was asked: "hands/alma" stays, "hands" and an unknown page get the default
export const handsResolve = (sub, status, opts) => handsPlace(handsPageOf(sub) || handsDefaultPage(status, opts));

// The level control of an agent's page: [level, disabled] for each of the four steps. Alma never goes above "Ask me"
// (sdk/almahandsmodel.js ALMA_LEVEL), so "Full control" is shown and can't be chosen; where nothing can confirm a change
// (lockable false) only the level in force is enabled, as before.
export function handsLevelOptions(levels, agent, current, lockable) {
  return levels.map((l) => [l, (!lockable && l !== current) || (agent === 'alma' && l === 'full' && l !== current)]);
}

// Settings' search (searchmodel.js): the Hands page a query belongs to, or null. words: { page: text } of what each page
// shows, own: the AI section's own text (without Hands' pages). A query the AI page itself answers opens that page, as
// before; one found only in Hands' pages opens the first of them, in the column's order.
export function handsSearchPage(query, words, own, fold = (s) => String(s || '').toLowerCase()) {
  const q = fold(String(query || '').trim());
  if (!q || fold(own).includes(q)) return null;
  for (const p of HANDS_PAGES) if (words[p] && fold(words[p]).includes(q)) return p;
  return null;
}
