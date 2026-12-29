#!/usr/bin/env node
// gen-settings-search.mjs — writes apps/settings/searchkeys.js: for each Settings section, the locale keys of the text
// its page shows (row labels, choices, short notes), so Settings' search finds a section by any of them (BUG-18 of the
// ws170 QA: "Acomodar" found nothing, though Desktop & Dock has "Acomodar ventanas en los bordes de la pantalla").
//
// It reads the section's component (apps/settings/index.jsx GROUPS) and, recursively, every component of
// apps/settings it draws (and the Monitor's sections in Privacy), and keeps each literal key passed to t/tr/tOptional ('ns.key') whose English text is short
// (at most 80 characters: labels, not paragraphs). Keys built at run time are not seen.
//   node tools/gen-settings-search.mjs           write the file
//   node tools/gen-settings-search.mjs --check   exit 1 if it is out of date (server/tests/settings_search_test.mjs)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const dir = path.join(root, 'apps/settings');
const out = path.join(dir, 'searchkeys.js');
const MAX_TEXT = 80;

const files = fs.readdirSync(dir).filter((f) => f.endsWith('.jsx')).sort();
const sources = Object.fromEntries(files.map((f) => [f, fs.readFileSync(path.join(dir, f), 'utf8')]));
// what the Monitor registers in Settings → Privacy (apps/monitor/index.jsx, registerPrivacySection)
for (const f of ['Privacy.jsx', 'Firewall.jsx', 'FwRules.jsx', 'Blocklists.jsx']) {
  files.push(`monitor/${f}`);
  sources[`monitor/${f}`] = fs.readFileSync(path.join(root, 'apps/monitor', f), 'utf8');
}

// a top-level function's source: from its line to the first line that is only "}"; near: the file that draws it, looked
// in first (two files can have a Row of their own)
function body(name, near) {
  for (const f of near ? [near, ...files] : files) {
    const s = sources[f];
    const m = new RegExp(`^(?:export )?function ${name}\\(`, 'm').exec(s);
    if (!m) continue;
    const end = s.indexOf('\n}', m.index);
    return { src: s.slice(m.index, end < 0 ? s.length : end + 2), file: f };
  }
  return null;
}

const english = {};
for (const f of fs.readdirSync(path.join(root, 'assets/locales/en'))) {
  if (!f.endsWith('.json')) continue;
  const ns = f.slice(0, -5);
  for (const [k, v] of Object.entries(JSON.parse(fs.readFileSync(path.join(root, 'assets/locales/en', f), 'utf8')))) english[`${ns}.${k}`] = v;
}

// skip: components not walked into (the AI page's overview without the other rows' pages)
function keysOf(component, skip = []) {
  const seen = new Set(skip), keys = new Set();
  const walk = (name, depth, near) => {
    if (seen.has(name) || depth > 6) return;
    seen.add(name);
    const at = body(name, near);
    if (!at) return;
    const src = at.src;
    for (const m of src.matchAll(/\b(?:t|tr|tOptional)\(\s*'([a-z][A-Za-z0-9]*\.[A-Za-z0-9_.-]+)'/g)) {
      const v = english[m[1]];
      if (typeof v === 'string' && v.length <= MAX_TEXT) keys.add(m[1]);
    }
    for (const m of src.matchAll(/<([A-Z][A-Za-z0-9]*)/g)) walk(m[1], depth + 1, at.file);
  };
  walk(component, 0);
  return [...keys].sort();
}

// the sections, as index.jsx lists them: [id, Component, …]
const index = sources['index.jsx'];
const groups = /const GROUPS = \[([\s\S]*?)\n\];/.exec(index);
if (!groups) { console.error('gen-settings-search: GROUPS not found in apps/settings/index.jsx'); process.exit(1); }
const sections = [...groups[1].matchAll(/\['([a-z]+)', ([A-Za-z]+)/g)].map((m) => [m[1], m[2]]);

// The rows of each menu (apps/settings/menumodel.js) and what each one's page shows: [components, keys put together at
// run time], so a search opens the row that has the words (searchmodel.js searchPlace)
const { MENUS } = await import(path.join(dir, 'menumodel.js'));
const { PRIVACY_ROWS } = await import(path.join(dir, 'privacymodel.js'));
const ai = { writing: 'WritingPage', sentinela: 'SentinelaSettings', voice: 'VoicePage', 'hands/claude': 'HandsClaude', 'hands/alma': 'HandsAlma', 'hands/other': 'HandsOther',
  'hands/installed': 'HandsInstalled', 'hands/available': 'HandsAvailable', 'hands/settings': 'HandsGeneral', 'hands/audit': 'HandsAudit' };
const slots = { network: ['FirewallPrivacy'], rules: ['FirewallRulesPrivacy'], blocklists: ['BlocklistsPrivacy'], activity: ['MonitorPrivacy'], history: ['HistorySection'] };
const cloud = { overview: 'Overview', computer: 'HereAll', speed: 'SpeedAll', service: 'ServiceAll' };
const network = { wifi: ['WifiPage', 'InterfacePage'], vpn: ['VpnPage'] };
// what Sharing's page draws itself for a row, by its key: SharingSettings has the four of the remote desktop in one
const sharing = { access: [[], ['remote', 'remoteToggle', 'openFrom', 'fingerprint']], people: [['AccessSection'], ['who', 'allUsers', 'onlyGroup']], connection: [['ConnectionSection'], []],
  now: [[], ['connected', 'nobody', 'disconnect', 'thisSession', 'ownSession']], login: [['SshSection'], []], root: [['RootSshSection'], []], folders: [['FolderSharingSection'], []], passwords: [['PasswordForm'], ['fs.passwords', 'fs.passwordSet', 'fs.passwordUnset']] };
const ROWS = {
  ai: (id) => (id === 'overview' ? [['AISettings'], []] : ai[id] ? [[ai[id]], []] : [[], [`settings.aiStore.tech.${id}`]]),
  privacy: (id) => { const r = PRIVACY_ROWS[id]; return [slots[id] || [], [...r.perms, ...(r.share ? [r.share] : [])].flatMap((p) => [`privacy.perm.${p}`, `privacy.permHint.${p}`])]; },
  cloud: (id) => [[cloud[id]], []],
  network: (id) => [network[id], []],
  sharing: (id) => [sharing[id][0], sharing[id][1].map((k) => `settings.sharing.${k}`)],
};
const short = (k) => typeof english[k] === 'string' && english[k].length <= MAX_TEXT;
const rowKeys = {};
for (const [section, m] of Object.entries(MENUS)) {
  if (!ROWS[section]) { console.error(`gen-settings-search: no pages for the menu of ${section}`); process.exit(1); }
  rowKeys[section] = {};
  for (const r of m.groups.flatMap((g) => g.rows)) {
    const [comps, extra] = ROWS[section](r.id);
    for (const c of comps) if (!body(c)) { console.error(`gen-settings-search: ${c} not found`); process.exit(1); }
    const skip = r.id === 'overview' ? [...Object.values(ai), 'HandsDetail'] : [];
    rowKeys[section][r.id] = [...new Set([...comps.flatMap((c) => keysOf(c, skip)), ...extra.filter(short)])].sort();
  }
}

let text = '// searchkeys.js — GENERATED by tools/gen-settings-search.mjs; do not edit by hand. For each Settings section, the locale\n'
  + '// keys of the short text its page shows: Settings\' search finds the section by any of them (apps/settings/searchmodel.js).\n'
  + 'export const SECTION_KEYS = {\n';
for (const [id, comp] of sections) text += `  ${id}: ${JSON.stringify([...new Set([...keysOf(comp), ...Object.values(rowKeys[id] || {}).flat()])].sort())},\n`;
text += '};\n';
text += '// the same for each row of a section\'s menu (menumodel.js): a search opens the row that has the words\n'
  + 'export const ROW_KEYS = {\n';
for (const [section, rows] of Object.entries(rowKeys)) {
  text += `  ${section}: {\n`;
  for (const [id, keys] of Object.entries(rows)) text += `    ${JSON.stringify(id)}: ${JSON.stringify(keys)},\n`;
  text += '  },\n';
}
text += '};\n';

if (process.argv.includes('--check')) {
  const now = fs.existsSync(out) ? fs.readFileSync(out, 'utf8') : '';
  if (now !== text) { console.error('apps/settings/searchkeys.js is out of date: node tools/gen-settings-search.mjs'); process.exit(1); }
  process.exit(0);
}
fs.writeFileSync(out, text);
console.log(`apps/settings/searchkeys.js: ${sections.length} sections, ${sections.reduce((a, [, c]) => a + keysOf(c).length, 0)} keys`);
