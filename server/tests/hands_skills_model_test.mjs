// hands_skills_model_test.mjs — Settings → Artificial intelligence → Hands → Skills, its pure part
// (apps/settings/handspagemodel.js, 2026-12-04): which apps the Installed page lists (the rule Alma's loop reads skills
// with: a system app's well-formed ones), what a skill is called in the desktop's language, the sentence shown with
// each control under the name the app draws it with, the JSON of "View the declaration" and "Export…", the file name
// that never replaces one that is there, and the apps Available names. The real manifests in every UI language too.
//   node tests/hands_skills_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { skillApps, skilllessApps, skillTitle, skillRows, skillSummary, skillsDeclaration, skillsMarkdown, skillPhrases, skillExportPath, SKILL_EXPORT_TRIES } from '../../apps/settings/handspagemodel.js';
import { skillsOf, declaredSkills, skillHow, skillLine } from '../../sdk/almaskills.js';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
let n = 0, bad = 0;
const ok = (name, v) => { n++; if (!v) { bad++; console.log(`✗ ${name}`); } };
const eq = (name, a, b) => ok(`${name}: ${JSON.stringify(a)} ≠ ${JSON.stringify(b)}`, JSON.stringify(a) === JSON.stringify(b));

const sk = (id, risk, how, say) => ({ id, risk, how, say });
const notes = { id: 'notes', name: 'Notes', system: true, Icon: 'icon', skills: [
  sk('new-note', 'write', 'To make a new note: click the button "{t:notes.new}". Then done.', { en: ['new note', 'create a note'], es: ['nueva nota'], pt: ['nova nota'] }),
  sk('search', 'read', 'Type in the field "{t:notes.search}".', { en: ['search notes'], es: ['buscar en notas'] })] };
const calc = { id: 'calculator', name: 'Calculator', system: true, skills: [sk('compute', 'write', 'Type the sum, then "=".', { en: ['calculate'], 'zh-Hans': ['计算'] })] };
const plain = { id: 'photos', name: 'Photos', system: true };
const empty = { id: 'clock', name: 'Clock', system: true, skills: [{ id: 'Bad Id', risk: 'write', how: 'x' }] };
const pkg = { id: 'thirdparty', name: 'Third', system: false, skills: [sk('act', 'write', 'Click it.', { en: ['do it'] })] };
const linux = { id: 'gimp', name: 'GIMP', skills: [sk('act', 'read', 'Look.', { en: ['look'] })] };
const apps = [pkg, notes, plain, linux, calc, empty, null, { name: 'no id', system: true }];

// which skills are read at all: the loop's rule
eq('a system app\'s skills are read', declaredSkills(notes), notes.skills);
eq('a package\'s, a Linux app\'s and nobody\'s are not', [declaredSkills(pkg), declaredSkills(linux), declaredSkills(null)], [null, null, null]);

// Installed
const list = skillApps(apps);
eq('installed: only system apps with well-formed skills, by name', list.map((a) => a.id), ['calculator', 'notes']);
eq('installed: the skills are the ones Alma is given', list[1].skills, skillsOf(notes));
ok('installed: the app\'s icon comes along', list[1].Icon === 'icon');
eq('installed: the name in the desktop\'s language', skillApps(apps, (a) => ({ notes: 'Notas', calculator: 'Calculadora' })[a.id]).map((a) => a.name), ['Calculadora', 'Notas']);
eq('installed: nothing', [skillApps(null), skillApps([]), skillApps([pkg, linux, plain])], [[], [], []]);
// Available
eq('available: LordOS\'s own apps that declare none, by name; never a package or a Linux app', skilllessApps(apps), ['Clock', 'Photos']);
eq('available: nothing', [skilllessApps(null), skilllessApps([notes])], [[], []]);

// what a skill is called
const s0 = skillsOf(notes)[0], s1 = skillsOf(notes)[1], c0 = skillsOf(calc)[0];
eq('title: the first way of asking in the desktop\'s language, with a capital', [skillTitle(s0, 'en'), skillTitle(s0, 'es'), skillTitle(s0, 'pt')], ['New note', 'Nueva nota', 'Nova nota']);
eq('title: a language it has no phrase for gets English', [skillTitle(s0, 'ja'), skillTitle(s1, 'pt'), skillTitle(s0, undefined)], ['New note', 'Search notes', 'New note']);
eq('title: a script\'s code, then its language', [skillTitle(c0, 'zh-Hans'), skillTitle({ id: 'x', say: { zh: ['计算'] } }, 'zh-Hant')], ['计算', '计算']);
eq('title: no English: any phrase, then the id', [skillTitle({ id: 'only-es', say: { es: ['hola'] } }, 'de'), skillTitle({ id: 'bare', say: {} }, 'en'), skillTitle({ id: 'bare' }, 'en')], ['Hola', 'Bare', 'Bare']);
eq('title: an empty list is passed over; a first letter outside ASCII', [skillTitle({ id: 'x', say: { es: [], en: ['élan'] } }, 'es'), skillTitle({ id: 'x', say: { en: ['ñandú'] } }, 'en')], ['Élan', 'Ñandú']);
eq('summary: a card\'s line', skillSummary(list[1], 'es'), 'Nueva nota · Buscar en notas');

// the table
const labels = { 'notes.new': 'Nueva nota', 'notes.search': 'Buscar' };
const t = (k) => labels[k] ?? k;
eq('rows: title, type and the sentence with the controls\' names', skillRows(list[1], 'es', t), [
  { id: 'new-note', title: 'Nueva nota', risk: 'write', how: 'To make a new note: click the button "Nueva nota". Then done.' },
  { id: 'search', title: 'Buscar en notas', risk: 'read', how: 'Type in the field "Buscar".' }]);
eq('rows: the sentence is the one in Alma\'s line', `notes: ${skillRows(list[1], 'es', t)[0].how}`, skillLine(notes, s0, t));
eq('rows: a name that does not exist shows as …, never a key', skillRows(list[1], 'en', (k) => k).map((r) => r.how), ['To make a new note: click the button "…". Then done.', 'Type in the field "…".']);
eq('rows: no app, no rows', [skillRows(null, 'en', t), skillRows({}, 'en', t)], [[], []]);
eq('how: null when a name is missing', [skillHow(s0, (k) => k), skillHow(s0, null)], [null, null]);

// the declaration
const json = skillsDeclaration(list[1]);
eq('declaration: the app and its skills as read, nothing else', JSON.parse(json), { app: 'notes', skills: skillsOf(notes) });
ok('declaration: indented, ends with a line break, no icon', json.includes('\n  "skills": [') && json.endsWith('}\n') && !json.includes('icon'));

// the declaration a person reads: Markdown made from the validated skills
const W = { type: 'Tipo', read: 'Solo mira', write: 'Actúa: pregunta antes', how: 'Cómo lo hace Alma', ways: 'Formas de pedirlo' };
eq('markdown: the app, then each skill with its type, its sentence and the ways to ask in the desktop\'s language', skillsMarkdown({ ...list[1], name: 'Notas' }, 'es', t, W),
  ['# Notas', '', '## Nueva nota', '', '**Tipo:** Actúa: pregunta antes', '', '**Cómo lo hace Alma:** To make a new note: click the button "Nueva nota". Then done.', '', '**Formas de pedirlo:**', '', '- nueva nota',
    '', '## Buscar en notas', '', '**Tipo:** Solo mira', '', '**Cómo lo hace Alma:** Type in the field "Buscar".', '', '**Formas de pedirlo:**', '', '- buscar en notas', ''].join('\n'));
eq('markdown: a language the skill has no phrase in gets the English ones; English labels by default', skillsMarkdown(list[1], 'pt', t).split('\n').slice(-6), ['**How Alma does it:** Type in the field "Buscar".', '', '**Ways to ask:**', '', '- search notes', '']);
eq('markdown: phrases of the language, its script\'s, English, any', [skillPhrases(s0, 'es'), skillPhrases(c0, 'zh-Hans'), skillPhrases(s1, 'pt'), skillPhrases({ say: { es: ['hola'] } }, 'de'), skillPhrases({}, 'en')], [['nueva nota'], ['计算'], ['search notes'], ['hola'], []]);
{ const evil = { id: 'x', name: '# Not a [heading](http://x) *really*', skills: [{ id: 'a', risk: 'read', how: 'one\n## two `code` <b> | _x_', say: { en: ['- a list', '# h'] } }] };
  const m = skillsMarkdown(evil, 'en', t);
  eq('markdown: a text of a manifest starts no heading, list, link or emphasis of its own', m.split('\n').filter((l) => /^#{1,2} /.test(l)).length, 2);
  ok('markdown: and stays one line', m.includes('one \\#\\# two \\`code\\` \\<b\\> \\| \\_x\\_') && m.includes('- - a list') && m.includes('- \\# h') && m.startsWith('# \\# Not a \\[heading\\](http://x) \\*really\\*')); }
eq('markdown: an app with no skills is its name alone', skillsMarkdown({ id: 'x', name: 'X', skills: [] }, 'en', t), '# X\n');

// Export…
const taken = (names) => (p) => names.includes(p);
eq('export: <app-id>.skill.md in the folder, the readable form; "Export JSON" writes .skill.json', [skillExportPath('/home/demo/Downloads', 'notes', taken([])), skillExportPath('/home/demo/Downloads', 'notes', taken([]), 'json')],
  ['/home/demo/Downloads/notes.skill.md', '/home/demo/Downloads/notes.skill.json']);
eq('export: no other kind of file', [skillExportPath('/d', 'notes', taken([]), 'sh'), skillExportPath('/d', 'notes', taken([]), '')], [null, null]);
eq('export: a taken name is never replaced', skillExportPath('/home/demo/Downloads/', 'notes', taken(['/home/demo/Downloads/notes.skill.md'])), '/home/demo/Downloads/notes-2.skill.md');
eq('export: the next free number', skillExportPath('/d', 'notes', taken(['/d/notes.skill.md', '/d/notes-2.skill.md', '/d/notes-3.skill.md'])), '/d/notes-4.skill.md');
eq('export: no free name, no path', skillExportPath('/d', 'notes', () => true), null);
{ let asked = 0; skillExportPath('/d', 'notes', () => { asked++; return true; }); eq('export: it stops asking', asked, SKILL_EXPORT_TRIES); }
eq('export: an id that is not a file name gives none', [skillExportPath('/d', '../x', taken([])), skillExportPath('/d', 'a/b', taken([])), skillExportPath('/d', '', taken([])), skillExportPath('/d', '.hidden', taken([])), skillExportPath('/d', null, taken([])), skillExportPath('/d', 'a..b', taken([]))],
  [null, null, null, null, null, null]);

// the real apps, in every UI language: a title, a whole sentence and a declaration that reads back
const appsDir = path.join(root, 'apps'), locDir = path.join(root, 'assets/locales');
const real = fs.readdirSync(appsDir).filter((id) => fs.existsSync(path.join(appsDir, id, 'manifest.json')))
  .map((id) => ({ ...JSON.parse(fs.readFileSync(path.join(appsDir, id, 'manifest.json'), 'utf8')), system: true }));
const withSkills = skillApps(real);
ok(`the system apps that declare skills are listed (${withSkills.map((a) => a.id).join(', ')})`, ['notes', 'calculator', 'clock', 'settings', 'calendar', 'files'].every((id) => withSkills.some((a) => a.id === id)));
eq('every system app is on one page or the other', withSkills.length + skilllessApps(real).length, real.length);
const langs = fs.readdirSync(locDir).filter((l) => fs.existsSync(path.join(locDir, l, 'hands.json')));
ok(`every UI language is checked (${langs.length})`, langs.length >= 35);
const KEYS = ['page.installed', 'skills.fromLordos', 'skills.none', 'skills.colAction', 'skills.colHow', 'skills.colType', 'skills.colWho', 'skills.read', 'skills.write', 'skills.howNote',
  'skills.view', 'skills.hide', 'skills.export', 'skills.exportJson', 'skills.ways', 'skills.more', 'skills.without', 'skills.withoutWhy', 'settings.actions', 'settings.agentAlma'];
for (const l of langs) {
  const cat = {};
  for (const f of fs.readdirSync(path.join(locDir, l)).filter((x) => x.endsWith('.json'))) for (const [k, v] of Object.entries(JSON.parse(fs.readFileSync(path.join(locDir, l, f), 'utf8')))) cat[`${f.slice(0, -5)}.${k}`] = v;
  const tl = (k) => (typeof cat[k] === 'string' ? cat[k] : k);
  for (const k of KEYS) ok(`${l}: hands.${k} exists`, `hands.${k}` in cat);
  ok(`${l}: the placeholder's text is gone`, !('hands.skills.what' in cat) && !('hands.skills.soon' in cat));
  ok(`${l}: the notices Export… says exist`, typeof cat['logs.exported'] === 'string' && cat['logs.exported'].includes('{path}') && typeof cat['logs.exportFailed'] === 'string');
  for (const a of withSkills) {
    const rows = skillRows(a, l, tl);
    ok(`${l}: ${a.id} has a row per skill`, rows.length === a.skills.length && rows.length > 0);
    for (const r of rows) ok(`${l}: ${a.id} ${r.id}: a title with a capital and a whole sentence (every control has its name; a name may end in … as "Open folder…" does)`, r.title.length > 0 && r.title[0] === r.title[0].toUpperCase() && !r.how.includes('{t:') && skillHow(a.skills.find((s) => s.id === r.id), tl) === r.how && (r.risk === 'read' || r.risk === 'write'));
  }
}
for (const a of withSkills) {
  const back = JSON.parse(skillsDeclaration(a));
  ok(`${a.id}: the readable declaration has a heading per skill and no JSON`, skillsMarkdown(a, 'en', (k) => k).split('\n').filter((l) => l.startsWith('## ')).length === a.skills.length && !skillsMarkdown(a, 'en', (k) => k).includes('{"'));
  ok(`${a.id}: the declaration reads back as the skills Alma is given`, back.app === a.id && JSON.stringify(skillsOf(back)) === JSON.stringify(a.skills));
  ok(`${a.id}: an export name`, skillExportPath('/d', a.id, () => false) === `/d/${a.id}.skill.md` && skillExportPath('/d', a.id, () => false, 'json') === `/d/${a.id}.skill.json`);
}

console.log(bad ? `hands-skills-model-test: ${bad} of ${n} failed` : `hands-skills-model-test: ${n} passed`);
process.exit(bad ? 1 : 0);
