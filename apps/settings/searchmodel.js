// searchmodel.js — Settings' search (apps/settings/index.jsx): what each section is found by. Pure, node-tested by
// server/tests/settings_search_test.mjs.
// What a section is found by in the search: its name, its keywords and, for AI, the names of its functions and
// capabilities as they are shown (✨ Writing, Sentinela, Hands, Brain, Voice…; BUG-4 of the 0.8.9.6.2 QA: "Escritura"
// found nothing), and the short text its page shows: every row label, choice and short note (searchkeys.js, generated
// from the pages by tools/gen-settings-search.mjs; BUG-18 of the ws170 QA: "Acomodar" found nothing). Accents and case
// don't count ("musica" finds "Música").
import { SECTION_KEYS, HANDS_KEYS } from './searchkeys.js';
import { HANDS_PAGES, HANDS_LABEL, handsSearchPage } from './handspagemodel.js';

const AI_NAMES = ['writing.name', 'sentinela.name', 'hands.name', 'settings.aiStore.cap.brain', 'settings.aiStore.cap.ear',
  'settings.aiStore.cap.voice', 'settings.aiStore.cap.eye', 'settings.aiStore.cap.img'];
export const foldSearch = (s) => String(s || '').normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase();
export function sectionWords(id, tr) {
  const words = [tr(`settings.section.${id}`), tr(`settings.keywords.${id}`)];
  if (id === 'ai') for (const k of AI_NAMES) words.push(tr(k));
  for (const k of SECTION_KEYS[id] || []) words.push(String(tr(k)).replace(/\{[^}]*\}/g, ' '));
  return words.join(' ');
}

// (2026-12-04) Hands' settings are pages of their own inside the AI section (HandsPage.jsx): what each is found by (its
// name in the column and the short text it shows, searchkeys.js HANDS_KEYS), and the page a query opens when the AI
// page itself doesn't answer it ("audit" → Audit trail, "motion" → General → Settings), or null.
const clean = (s) => String(s).replace(/\{[^}]*\}/g, ' ');
export const handsPageWords = (page, tr) => [tr(HANDS_LABEL[page]), ...(HANDS_KEYS[page] || []).map((k) => clean(tr(k)))].join(' ');
export function handsSearchFor(query, tr) {
  const inHands = new Set(Object.values(HANDS_KEYS).flat());
  const own = [tr('settings.section.ai'), tr('settings.keywords.ai'), ...AI_NAMES.map((k) => tr(k)), ...(SECTION_KEYS.ai || []).filter((k) => !inHands.has(k)).map((k) => clean(tr(k)))].join(' ');
  return handsSearchPage(query, Object.fromEntries(HANDS_PAGES.map((p) => [p, handsPageWords(p, tr)])), own, foldSearch);
}
