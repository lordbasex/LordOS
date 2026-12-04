// handspagemodel.js — Settings → Artificial intelligence → Hands, its pure part (2026-12-04; node-tested by
// server/tests/hands_page_model_test.mjs). Hands' settings are one short page per entry of its own column
// (HandsPage.jsx), each a place of the AI section (subpage.js): "hands/claude", "hands/alma", "hands/other",
// "hands/installed", "hands/available", "hands/settings", "hands/audit". A bare "hands" (the Hands card, an older link)
// is turned into one of them where it is opened, never stored: the mouse's Back would otherwise walk into it again.
import { skillsOf, skillHow, declaredSkills } from '../../sdk/almaskills.js';

// The column, in its order: [group, pages]. A group's title is a text key, null for the agents' own names.
export const HANDS_NAV = Object.freeze([
  ['agents', Object.freeze(['claude', 'alma', 'other'])],
  ['skills', Object.freeze(['installed', 'available'])],
  ['general', Object.freeze(['settings', 'audit'])],
]);
export const HANDS_PAGES = Object.freeze(HANDS_NAV.flatMap(([, pages]) => pages));
// Skills' two pages (docs/HANDS.md "Its settings"): their title names the group too, "Skills · Installed"
export const HANDS_SKILL_PAGES = Object.freeze(['installed', 'available']);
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

// ---- Skills (docs/HANDS.md "App skills"): what the installed apps declare, as the page lists it ----
// Read through the rule Alma's loop reads them with (sdk/almaskills.js declaredSkills, skillsOf): a system app's
// well-formed skills, nothing else. The page shows them and writes a copy; it changes none and adds no way to act.

// apps: the launcher's (sdk listApps), nameOf(app) → its name in the desktop's language.
// → the apps that declare skills, by name: [{ id, name, skills, Icon }]
export function skillApps(apps, nameOf = (a) => a.name) {
  const out = [];
  for (const a of Array.isArray(apps) ? apps : []) {
    if (!a || typeof a.id !== 'string') continue;
    const skills = skillsOf({ skills: declaredSkills(a) });
    if (skills.length) out.push({ id: a.id, name: String(nameOf(a) || a.name || a.id), skills, Icon: a.Icon });
  }
  return out.sort((x, y) => x.name.localeCompare(y.name) || (x.id < y.id ? -1 : 1));
}
// the names of LordOS's own apps that declare none (Skills → Available), in order. Since 2026-12-04 every app declares
// its everyday actions unless it is left out on purpose (tests/alma_hands_model_test.mjs NO_SKILLS, with each reason)
export function skilllessApps(apps, nameOf = (a) => a.name) {
  return (Array.isArray(apps) ? apps : []).filter((a) => a && typeof a.id === 'string' && a.system && !skillsOf(a).length)
    .map((a) => String(nameOf(a) || a.name || a.id)).sort((x, y) => x.localeCompare(y));
}
// What a skill is called on the page: the first way people ask for it in the desktop's language ("zh-Hans", then "zh"),
// else in English, else in any language, else its id; its first letter a capital.
export function skillTitle(skill, lang) {
  const say = (skill && skill.say) || {};
  const l = typeof lang === 'string' ? lang : '';
  const pick = [l, l.split('-')[0], 'en', ...Object.keys(say)].map((k) => (Array.isArray(say[k]) ? say[k][0] : null)).find((x) => typeof x === 'string' && x.trim());
  const s = (pick || (skill && skill.id) || '').trim();
  const first = [...s][0] || '';
  return first.toUpperCase() + s.slice(first.length);
}
// The table of one app: [{ id, title, how, risk }]. `how` is the sentence Alma is given, each control under the name
// the app draws it with (t); where a name is missing Alma gets no line, and the page shows the sentence with "…" there.
export function skillRows(app, lang, t) {
  return ((app && app.skills) || []).map((s) => ({ id: s.id, title: skillTitle(s, lang), risk: s.risk,
    how: skillHow(s, t) ?? s.how.replace(/\{t:[^}]*\}/g, '…') }));
}
// a card's line: the app's actions, by their titles
export const skillSummary = (app, lang) => ((app && app.skills) || []).map((s) => skillTitle(s, lang)).join(' · ');
// "Export JSON": the skills as they were read, the machine's form (the manifest's own; it stays the source)
export const skillsDeclaration = (app) => `${JSON.stringify({ app: app.id, skills: app.skills }, null, 2)}\n`;
// "View the declaration", Copy and "Export…": the same skills for a person, as Markdown (the maintainer's decision,
// 2026-12-04: a skill is shown in human form, never as JSON). Made from the validated skills, never the other way:
//   # <App name>
//   ## <title>          the first way people ask for it, as on the table
//   **Type:** Only looks | Acts: asks first
//   **How Alma does it:** the sentence, each control under the name the app draws it with
//   **Ways to ask:** and a list: the phrases of the desktop's language, English when the skill has none in it
// words: the page's own labels { type, read, write, how, ways } (hands.skills.*), so this stays pure. A text of a
// manifest is one line and cannot start a heading, a list or a link of its own (mdText).
const mdText = (s) => String(s == null ? '' : s).replace(/\s+/g, ' ').trim().replace(/([\\`*_~[\]<>#|])/g, '\\$1');
export function skillPhrases(skill, lang) {
  const say = (skill && skill.say) || {};
  const l = typeof lang === 'string' ? lang : '';
  const list = [l, l.split('-')[0], 'en', ...Object.keys(say)].map((k) => (Array.isArray(say[k]) ? say[k].filter((x) => typeof x === 'string' && x.trim()) : [])).find((x) => x.length);
  return list || [];
}
export function skillsMarkdown(app, lang, t, words = {}) {
  const w = { type: 'Type', read: 'Only looks', write: 'Acts: asks first', how: 'How Alma does it', ways: 'Ways to ask', ...words };
  const out = [`# ${mdText((app && app.name) || (app && app.id) || '')}`];
  for (const r of skillRows(app, lang, t)) {
    const skill = app.skills.find((s) => s.id === r.id);
    out.push('', `## ${mdText(r.title)}`, '', `**${mdText(w.type)}:** ${mdText(r.risk === 'read' ? w.read : w.write)}`, '', `**${mdText(w.how)}:** ${mdText(r.how)}`);
    const ways = skillPhrases(skill, lang);
    if (ways.length) out.push('', `**${mdText(w.ways)}:**`, '', ...ways.map((p) => `- ${mdText(p)}`));
  }
  return `${out.join('\n')}\n`;
}
// Where "Export…" writes: <dir>/<app-id>.skill.md ("Export JSON": .skill.json), and never over a file that is there: "-2", "-3" … before the
// extension. exists(path) → whether something has that name. null when no name is free.
export const SKILL_EXPORT_TRIES = 999;
export function skillExportPath(dir, id, exists, ext = 'md') {
  if (typeof id !== 'string' || !/^[a-z0-9][a-z0-9._-]{0,63}$/i.test(id) || id.includes('..') || (ext !== 'md' && ext !== 'json')) return null;
  const base = String(dir || '').replace(/\/+$/, '');
  for (let n = 1; n <= SKILL_EXPORT_TRIES; n++) {
    const path = `${base}/${id}${n > 1 ? `-${n}` : ''}.skill.${ext}`;
    if (!exists(path)) return path;
  }
  return null;
}
