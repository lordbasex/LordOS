// hands_page_model_test.mjs — Settings → Artificial intelligence → Hands, its pure part (apps/settings/handspagemodel.js,
// 2026-12-04): the column's pages and their places, the page a bare "hands" opens (paused → General → Settings, the
// page chosen last, the agent connected), Alma's level never offered above "Ask me", and the page a search opens, in
// every UI language (apps/settings/searchmodel.js handsSearchFor).
//   node tests/hands_page_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  HANDS_NAV, HANDS_PAGES, HANDS_SKILL_PAGES, HANDS_LABEL, HANDS_GROUP, isHandsPlace, handsPageOf, handsPlace, handsConnected, handsClientsOf, handsDefaultPage, handsResolve,
  handsLevelOptions, handsSearchPage,
} from '../../apps/settings/handspagemodel.js';
import { handsSearchFor, handsPageWords, foldSearch, sectionWords } from '../../apps/settings/searchmodel.js';
import { HANDS_KEYS, SECTION_KEYS } from '../../apps/settings/searchkeys.js';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
let n = 0, bad = 0;
const ok = (name, v) => { n++; if (!v) { bad++; console.log(`✗ ${name}`); } };
const eq = (name, a, b) => ok(`${name}: ${JSON.stringify(a)}`, JSON.stringify(a) === JSON.stringify(b));

// the column
eq('the pages, in the column\'s order', HANDS_PAGES, ['claude', 'alma', 'other', 'installed', 'available', 'settings', 'audit']);
eq('the groups', HANDS_NAV.map(([g]) => g), ['agents', 'skills', 'general']);
eq('Skills\' two pages', HANDS_SKILL_PAGES, ['installed', 'available']);
ok('every page has a name and every group a title', HANDS_PAGES.every((p) => typeof HANDS_LABEL[p] === 'string') && HANDS_NAV.every(([g]) => typeof HANDS_GROUP[g] === 'string'));
// places
ok('a Hands place', isHandsPlace('hands') && isHandsPlace('hands/alma') && !isHandsPlace('voice') && !isHandsPlace(null) && !isHandsPlace('handsome'));
eq('the page of a place', [handsPageOf('hands/alma'), handsPageOf('hands'), handsPageOf('hands/nope'), handsPageOf('voice'), handsPageOf(null)], ['alma', null, null, null, null]);
eq('the place of a page', [handsPlace('audit'), handsPlace('nope')], ['hands/audit', 'hands/settings']);
// who is connected
const claude = { bus: ':1.7', kind: 'claude', state: 'granted' }, other = { bus: ':1.9', kind: 'other', state: 'granted' };
const asking = { bus: ':1.8', kind: 'other', state: 'asking' }, free = { bus: ':1.5', kind: 'claude', state: 'free' };
eq('connected: only what the person let in', handsConnected({ clients: [claude, other, asking, free] }), { claude: 1, other: 1 });
eq('connected: nothing', [handsConnected(null), handsConnected({}), handsConnected({ clients: 'x' })], [{ claude: 0, other: 0 }, { claude: 0, other: 0 }, { claude: 0, other: 0 }]);
eq('a page\'s connections', [handsClientsOf({ clients: [claude, other, asking, free] }, 'claude').map((c) => c.bus), handsClientsOf({ clients: [claude, other, asking, free] }, 'other').map((c) => c.bus)], [[':1.7'], [':1.9', ':1.8']]);
// the default page
eq('default: nothing connected', handsDefaultPage({ clients: [] }), 'settings');
eq('default: Claude Code connected', handsDefaultPage({ clients: [claude] }), 'claude');
eq('default: Claude Code and another', handsDefaultPage({ clients: [other, claude] }), 'claude');
eq('default: only another program', handsDefaultPage({ clients: [other] }), 'other');
eq('default: one that only asks is not connected', handsDefaultPage({ clients: [asking] }), 'settings');
eq('default: the page chosen last wins over the connection', handsDefaultPage({ clients: [claude] }, { last: 'audit' }), 'audit');
eq('default: an unknown last page is ignored', handsDefaultPage({ clients: [] }, { last: 'nope' }), 'settings');
eq('default: paused wins over everything', handsDefaultPage({ clients: [claude] }, { paused: true, last: 'alma' }), 'settings');
eq('resolve: a page asked for stays', handsResolve('hands/alma', { clients: [claude] }, { paused: true }), 'hands/alma');
eq('resolve: a bare hands', [handsResolve('hands', { clients: [claude] }), handsResolve('hands', {}, { paused: true }), handsResolve('hands/nope', {}, { last: 'other' })], ['hands/claude', 'hands/settings', 'hands/other']);
// levels
const L = ['readonly', 'safe', 'approve', 'full'];
eq('Claude Code: every level', handsLevelOptions(L, 'claude', 'approve', true), [['readonly', false], ['safe', false], ['approve', false], ['full', false]]);
eq('Alma: Full control is shown and can\'t be chosen', handsLevelOptions(L, 'alma', 'readonly', true), [['readonly', false], ['safe', false], ['approve', false], ['full', true]]);
eq('Alma: a stored Full control stays the one shown', handsLevelOptions(L, 'alma', 'full', true).find(([l]) => l === 'full'), ['full', false]);
eq('nothing can confirm: only the level in force', handsLevelOptions(L, 'other', 'safe', false), [['readonly', true], ['safe', false], ['approve', true], ['full', true]]);
// the search's rule
eq('search: the AI page answers first', handsSearchPage('alma', { alma: 'Alma level' }, 'Alma, the soul'), null);
eq('search: only a Hands page', handsSearchPage('  Audit ', { settings: 'switch', audit: 'Audit trail' }, 'voice brain'), 'audit');
eq('search: the first page in the column\'s order', handsSearchPage('level', { other: 'level', claude: 'level' }, ''), 'claude');
eq('search: nothing typed, nothing found', [handsSearchPage('', { audit: 'x' }, ''), handsSearchPage('zzz', { audit: 'x' }, '')], [null, null]);
// the generated keys: a page's own rows, never what another AI page shows too
ok('every page has its generated keys', HANDS_PAGES.every((p) => Array.isArray(HANDS_KEYS[p])) && Object.keys(HANDS_KEYS).length === HANDS_PAGES.length);
ok('the rows are on their pages', HANDS_KEYS.settings.includes('hands.settings.toggle') && HANDS_KEYS.settings.includes('hands.settings.motionTitle') && HANDS_KEYS.settings.includes('hands.settings.allowTitle')
  && HANDS_KEYS.settings.includes('hands.settings.auditInputs') && HANDS_KEYS.audit.includes('hands.settings.auditDays') && HANDS_KEYS.audit.includes('hands.settings.auditOpen')
  && HANDS_KEYS.audit.includes('hands.settings.auditClear') && HANDS_KEYS.claude.includes('hands.settings.howTitle') && HANDS_KEYS.claude.includes('hands.settings.clients')
  && HANDS_KEYS.alma.includes('hands.settings.almaUse') && HANDS_KEYS.alma.includes('hands.settings.almaOpen') && HANDS_KEYS.installed.includes('hands.skills.view') && HANDS_KEYS.installed.includes('hands.skills.export')
  && HANDS_KEYS.installed.includes('hands.skills.colHow') && HANDS_KEYS.available.includes('hands.skills.without'));
ok('the AI section is still found by every one of them', Object.values(HANDS_KEYS).flat().every((k) => SECTION_KEYS.ai.includes(k)));
ok('what Sentinela shows too stays the AI page\'s', !HANDS_KEYS.alma.includes('sentinela.settings.model'));
// every language: the moved rows open their page; what the AI page says opens the AI page
const dir = path.join(root, 'assets/locales');
const langs = fs.readdirSync(dir).filter((l) => fs.existsSync(path.join(dir, l, 'hands.json')));
const ROWS = [['hands.settings.motionTitle', 'settings'], ['hands.settings.allowTitle', 'settings'], ['hands.settings.auditInputs', 'settings'], ['hands.settings.toggle', 'settings'],
  ['hands.settings.auditDays', 'audit'], ['hands.settings.auditClear', 'audit'], ['hands.settings.auditOpen', 'audit'], ['hands.settings.auditTitle', 'audit'],
  ['hands.settings.howTitle', 'claude'], ['hands.settings.agentClaude', 'claude'], ['hands.settings.almaUse', 'alma'], ['hands.settings.almaOpen', 'alma'],
  ['hands.settings.agentOther', 'other'], ['hands.skills.view', 'installed'], ['hands.skills.colHow', 'installed'], ['hands.skills.without', 'available']];
for (const l of langs) {
  const cat = {};
  for (const f of fs.readdirSync(path.join(dir, l)).filter((x) => x.endsWith('.json'))) for (const [k, v] of Object.entries(JSON.parse(fs.readFileSync(path.join(dir, l, f), 'utf8')))) cat[`${f.slice(0, -5)}.${k}`] = v;
  const tr = (k) => (k in cat ? (typeof cat[k] === 'string' ? cat[k] : Object.values(cat[k]).join(' ')) : k);
  const ai = foldSearch(sectionWords('ai', tr));
  for (const [k, page] of ROWS) {
    const text = String(tr(k)).replace(/\{[^}]*\}/g, ' ').trim();
    ok(`${l}: "${text}" finds the AI section`, ai.includes(foldSearch(text)) || !SECTION_KEYS.ai.includes(k));
    const got = handsSearchFor(text, tr);
    // a text the AI page's own words hold too (a short word inside a longer one) opens the AI page, which is right
    ok(`${l}: "${text}" opens ${page} (got ${got})`, got === page || (got === null && foldSearch([tr('settings.section.ai'), tr('settings.keywords.ai')].join(' ')).includes(foldSearch(text))) || (got !== null && foldSearch(handsPageWords(got, tr)).includes(foldSearch(text)) && HANDS_PAGES.indexOf(got) < HANDS_PAGES.indexOf(page)));
  }
  for (const k of ['writing.name', 'sentinela.name', 'settings.aiStore.cap.voice', 'hands.name']) ok(`${l}: "${tr(k)}" opens the AI page itself`, handsSearchFor(tr(k), tr) === null);
  ok(`${l}: nothing typed opens the AI page`, handsSearchFor('', tr) === null);
}
console.log(`hands-page-model-test: ${n} checks, ${bad} failures (${langs.length} languages)`);
process.exit(bad ? 1 : 0);
