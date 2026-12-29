// searchmodel.js — Settings' search (apps/settings/index.jsx): what each section is found by, and the row of its menu that
// a query opens. Pure, node-tested by server/tests/settings_search_test.mjs.
// What a section is found by in the search: its name, its keywords and, for AI, the names of its functions and
// capabilities as they are shown (✨ Writing, Sentinela, Hands, Brain, Voice…; BUG-4 of the 0.8.9.6.2 QA: "Escritura"
// found nothing), the names of its menu's rows, and the short text its page shows: every row label, choice and short note
// (searchkeys.js, generated from the pages by tools/gen-settings-search.mjs; BUG-18 of the ws170 QA: "Acomodar" found
// nothing). Accents and case don't count ("musica" finds "Música").
import { SECTION_KEYS, ROW_KEYS } from './searchkeys.js';
import { menuOf, menuRows } from './menumodel.js';

const AI_NAMES = ['writing.name', 'sentinela.name', 'hands.name', 'settings.aiStore.cap.brain', 'settings.aiStore.cap.ear',
  'settings.aiStore.cap.voice', 'settings.aiStore.cap.eye', 'settings.aiStore.cap.img'];
export const foldSearch = (s) => String(s || '').normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase();
const clean = (s) => String(s).replace(/\{[^}]*\}/g, ' ');
export function sectionWords(id, tr) {
  const words = [tr(`settings.section.${id}`), tr(`settings.keywords.${id}`)];
  if (id === 'ai') for (const k of AI_NAMES) words.push(tr(k));
  for (const g of menuOf(id)?.groups || []) { if (g.title) words.push(tr(g.title)); for (const r of g.rows) words.push(tr(r.label)); }
  for (const k of SECTION_KEYS[id] || []) words.push(clean(tr(k)));
  return words.join(' ');
}

// what a row of a section's menu is found by: its name and the short text its page shows
export const rowWords = (section, id, tr) => [tr(menuRows(section).find((r) => r.id === id)?.label || ''), ...((ROW_KEYS[section] || {})[id] || []).map((k) => clean(tr(k)))].join(' ');

// The place of a section that a query opens ("camera" → Privacy's "camera", "audit" → AI's "hands/audit"), or null: the
// section as it opens on its own. In order: the section's own name; a row's name; the name over a group, whose first row
// opens ("remote desktop"); the first row whose page shows the words. Hands' rows ("never") only by their words, after every other row's: "alma" is the AI page's own. Hands' own name
// is "hands", the page that fits now (handsnav.js), as its card in the overview opens.
export function searchPlace(section, query, tr) {
  const m = menuOf(section), q = foldSearch(String(query || '').trim());
  if (!m || !q || foldSearch(tr(`settings.section.${section}`)).includes(q)) return null;
  const rows = m.groups.flatMap((g) => g.rows.map((r) => ({ id: r.id, name: foldSearch(tr(r.label)), never: !!g.never })));
  const named = rows.find((r) => !r.never && r.name.includes(q));
  if (!named && section === 'ai' && foldSearch(tr('hands.name')).startsWith(q)) return 'hands';
  const over = named ? null : m.groups.find((g) => !g.never && g.title && g.rows.length && foldSearch(tr(g.title)).includes(q));
  const hit = named || (over && over.rows[0]) || rows.find((r) => foldSearch(rowWords(section, r.id, tr)).includes(q));
  return hit && hit.id !== m.home ? hit.id : null;
}
