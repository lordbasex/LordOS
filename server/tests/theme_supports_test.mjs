// theme_supports_test.mjs — (0.8.9.6.3) theme.json "supports" (sdk/thememeta.js): which of LordOS's appearance settings
// a theme follows, so Settings → Appearance (a style's General and Windows tabs) and Desktop & Dock leave out what it
// ignores; lord-themec's check of the field (tools/themec/themec.js, the same list); every official theme declares it;
// and the hero's Preview control (sdk/themecatalog.js), which shows the pictures only and never changes the mode.
// Run from server/: node tests/theme_supports_test.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { cleanThemeMeta, themeModePatch, cleanSupports, themeSupports, themeHides, communitySupports, SUPPORTS, OFFICIAL_ONLY, UNIVERSAL_SETTINGS, GENERAL_SUPPORTS, WINDOWS_SUPPORTS } from '../../sdk/thememeta.js';
import { galleryEntry } from '../../sdk/themegallery.js';
import { mergeStyles, PREVIEW_VIEWS, previewView, previewMode, heroHalves } from '../../sdk/themecatalog.js';
import { loadThemec } from './community_theme_install.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.join(here, '..', '..');
let ok = 0, bad = 0;
function eq(name, got, want) {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g === w) ok++;
  else { bad++; console.log(`FAIL ${name}\n  got  ${g}\n  want ${w}`); }
}

// ---- parsing ----
eq('no field: null (the theme says nothing)', cleanThemeMeta({}).supports, null);
eq('not a list: null', [cleanSupports('accent'), cleanSupports({ accent: true }), cleanSupports(null)], [null, null, null]);
eq('an empty list: it follows none', cleanThemeMeta({ supports: [] }).supports, []);
eq('known names in SUPPORTS order, each once; unknown, universal and non-strings dropped',
  cleanSupports(['snap', 'accent', 'snap', 'wobbly', 'mode', 7, null, 'windowButtonSize']), ['accent', 'windowButtonSize', 'snap']);
eq('case matters', cleanSupports(['Accent', 'SNAP']), []);
eq('a huge list is cut before it is read', cleanSupports([...Array(100).fill('x'), 'accent']), []);
eq('every name of SUPPORTS survives', cleanSupports([...SUPPORTS].reverse()), SUPPORTS);
eq('the tab lists are SUPPORTS names', [...GENERAL_SUPPORTS, ...WINDOWS_SUPPORTS].every((k) => SUPPORTS.includes(k)), true);
eq('no name is both declarable and universal', SUPPORTS.some((k) => UNIVERSAL_SETTINGS.includes(k)), false);

// ---- filtering ----
const meridian = { supports: ['transparency', 'windowButtonSide', 'windowMenuTiling', 'browserTabs'] };
eq('declared: shown', ['transparency', 'windowMenuTiling', 'browserTabs'].map((k) => themeSupports(meridian, k)), [true, true, true]);
eq('not declared: hidden (Meridian has no button sizes, no snapping, no Dock)',
  ['windowButtonSize', 'snap', 'dock', 'accent'].map((k) => themeSupports(meridian, k)), [false, false, false, false]);
eq('universal: always, declared or not', UNIVERSAL_SETTINGS.map((k) => [themeSupports(meridian, k), themeSupports({ supports: null }, k), themeSupports(null, k)]),
  UNIVERSAL_SETTINGS.map(() => [true, true, true]));
eq('a theme that says nothing: only the universal ones', SUPPORTS.map((k) => themeSupports({ supports: null }, k)), SUPPORTS.map(() => false));
eq('an unknown key is never shown', [themeSupports({ supports: SUPPORTS }, 'wobbly'), themeSupports({ supports: ['wobbly'] }, 'wobbly')], [false, false]);
eq('what a tab leaves out', [themeHides(meridian, WINDOWS_SUPPORTS), themeHides(meridian, GENERAL_SUPPORTS), themeHides({ supports: SUPPORTS }, WINDOWS_SUPPORTS)],
  [['windowButtonSize', 'focusBorder'], ['accent', 'accentCustom', 'widgetColor'], []]);

// ---- through the gallery: an installed theme keeps its list, a catalog style not installed here says nothing ----
const g = galleryEntry({ id: 'meridian', name: 'Meridian', community: true, ...cleanThemeMeta({ community: true, supports: meridian.supports }) });
eq('galleryEntry keeps supports', g.supports, meridian.supports);
eq('galleryEntry: none → null', galleryEntry({ id: 'x', name: 'X', community: true, ...cleanThemeMeta({ community: true }) }).supports, null);
const merged = mergeStyles([g], { format: 1, themes: [{ id: 'meridian', name: 'Meridian', version: '1.1.2' }, { id: 'other', name: 'Other', version: '1.0.0' }] });
eq('merged: installed keeps it, a listed-only one is null',
  [merged.find((e) => e.id === 'meridian').supports, merged.find((e) => e.id === 'other').supports], [meridian.supports, null]);

// ---- lord-themec: the same list, an error for a bad shape, a warning for an unknown name ----
const C = loadThemec();
eq('themec knows the same names', [...C.SUPPORTS], SUPPORTS);
const base = { name: 'T', description: 'A test.', community: true, author: 'Tests', license: 'MIT', version: '1.0.0' };
const compile = (extra) => C.compile({ id: 'tt', files: Object.entries({ 'theme.json': JSON.stringify({ ...base, ...extra }), 'index.jsx': 'export default 1;\n' })
  .map(([name, text]) => ({ name, size: text.length, text })) }).report;
const rules = (r, level) => r.findings.filter((f) => f.level === level && f.rule === 'manifest.supports').length;
{
  const good = compile({ supports: ['accent', 'snap'] });
  eq('themec: a good list passes', [rules(good, 'error'), rules(good, 'warning')], [0, 0]);
  const unknown = compile({ supports: ['accent', 'wobbly'] });
  eq('themec: an unknown name is a warning', [rules(unknown, 'error'), rules(unknown, 'warning')], [0, 1]);
  for (const v of ['accent', { accent: true }, [1], ['a b'], ['x'.repeat(40)], Array(33).fill('accent')]) {
    eq(`themec: ${JSON.stringify(v).slice(0, 30)} is an error`, rules(compile({ supports: v }), 'error'), 1);
  }
  eq('themec: no field is fine', rules(compile({}), 'error') + rules(compile({}), 'warning'), 0);
  // (0.8.9.6.3) "windowMenu": an object with known openers; an unknown opener or key is a warning, a bad shape an error
  const wr = (r, level) => r.findings.filter((f) => f.level === level && f.rule === 'manifest.windowMenu').length;
  const decl = (v) => compile({ supports: ['windowMenu'], windowMenu: v });
  eq('themec: knows the openers', [...C.OPENERS], ['icon', 'titlebarRightClick', 'altSpace', 'button', 'menuBar']);
  eq('themec: a good windowMenu passes', [wr(decl({ opener: ['icon', 'altSpace'], linuxMenuRow: false }), 'error'), wr(decl({ opener: ['icon'] }), 'warning')], [0, 0]);
  eq('themec: an unknown opener or key is a warning', [wr(decl({ opener: ['wobbly'] }), 'warning'), wr(decl({ other: 1 }), 'warning'), wr(decl({ opener: ['wobbly'] }), 'error')], [1, 1, 0]);
  for (const v of ['icon', ['icon'], { opener: 'icon' }, { opener: [1] }, { linuxMenuRow: 'no' }]) {
    eq(`themec: windowMenu ${JSON.stringify(v).slice(0, 30)} is an error`, wr(decl(v), 'error'), 1);
  }
  eq('themec: windowMenu without the supports name is a warning', wr(compile({ windowMenu: { opener: ['icon'] } }), 'warning'), 1);
}

// ---- the desktop cube: open to community themes since 2026-12-06 (AGENTS.md "The desktop cube") ----
eq('cube is a SUPPORTS name, and no name is official-only now', [SUPPORTS.includes('cube'), [...OFFICIAL_ONLY]], [true, []]);
eq('an official theme keeps cube', cleanThemeMeta({ supports: ['accent', 'cube'] }, 'cube').supports, ['accent', 'cube']);
eq('a community theme.json keeps cube', cleanThemeMeta({ community: true, supports: ['accent', 'cube'] }, 'x').supports, ['accent', 'cube']);
eq('cleanSupports community flag', [cleanSupports(['cube'], { community: true }), cleanSupports(['cube'])], [['cube'], ['cube']]);
eq('an installed theme (user) keeps it', communitySupports(['snap', 'cube']), ['snap', 'cube']);
eq('themeSupports: official, community and installed themes that list it', [themeSupports({ supports: ['cube'] }, 'cube'), themeSupports({ supports: ['cube'], community: true }, 'cube'),
  themeSupports({ supports: ['cube'], user: true }, 'cube'), themeSupports({ supports: ['snap'], user: true }, 'cube')], [true, true, true, false]);
eq('no official theme of 0.8.10 declares cube (inert without the Cube theme)',
  ['default', 'classic', 'workspaces', 'luna'].map((id) => cleanThemeMeta(JSON.parse(fs.readFileSync(path.join(root, 'themes', id, 'theme.json'), 'utf8')), id).supports.includes('cube')), [false, false, false, false]);
{
  const cr = (r, level) => r.findings.filter((f) => f.level === level && /supports/.test(f.rule)).length;
  eq('themec: cube in a community theme is no error', cr(compile({ supports: ['accent', 'cube'] }), 'error'), 0);
  eq('themec: no official-only names', [...C.OFFICIAL_ONLY], []);
  const lordCube = C.compile({ id: 'tt', files: Object.entries({ 'theme.json': JSON.stringify(base), 'index.jsx': "export default () => lord.cube.open({ mode: 'rotate' });\n" })
    .map(([name, text]) => ({ name, size: text.length, text })) }).report.findings.filter((f) => f.rule === 'lord.forbidden').length;
  eq('themec: lord.cube itself stays forbidden (themes use the SDK)', lordCube, 1);
  const idErr = (id) => C.compile({ id, files: Object.entries({ 'theme.json': JSON.stringify(base), 'index.jsx': 'export default 1;\n' })
    .map(([name, text]) => ({ name, size: text.length, text })) }).report.findings.filter((f) => f.rule === 'id').length;
  eq('themec: LordOS\'s own ids are refused (cube too, before it ships)', ['cube', 'default', 'classic', 'luna', 'workspaces', 'greeter', 'meridian'].map(idErr), [1, 1, 1, 1, 1, 1, 0]);
}

// sdk/themeapi.js: the community facade has the cube's names but the person's own ones; js_theme.c lets the facade's
// calls through, but never lord.cube.config
{
  const src = fs.readFileSync(path.join(root, 'sdk/themeapi.js'), 'utf8');
  const re = new RegExp(/export const PERSON_ONLY_SDK = (\/.*\/);/.exec(src)[1].slice(1, -1));
  const lists = ['COMPONENTS', 'FUNCTIONS'].flatMap((k) => [...new RegExp(`const ${k} = \\[([\\s\\S]*?)\\];`).exec(src)[1].matchAll(/'([\w$]+)'/g)].map((m) => m[1]));
  const caps = [.../const CAPABILITY = \{([\s\S]*?)\};/.exec(src)[1].matchAll(/'([\w$]+)'/g)].map((m) => m[1]);
  eq('the facade lists no person-only name', [...lists, ...caps].filter((n) => re.test(n)), []);
  eq('the facade drops person-only names before it freezes', /PERSON_ONLY_SDK\.test\(k\)\) delete sdk\[k\]/.test(src), true);
  eq('person-only: the Settings patch and desktops.js\'s hooks', ['cubePatch', 'cubeSwitch', 'cubeLeaving', 'takeCubeSwitched', 'openCube', 'cubeState'].map((n) => re.test(n)),
    [true, true, true, true, false, false]);
  const idx = fs.readFileSync(path.join(root, 'sdk/index.js'), 'utf8');
  const cubeExports = [...idx.matchAll(/export \{([^}]*)\} from '\.\/cube(model)?\.js'/g)].flatMap((m) => m[1].split(',').map((x) => x.trim()).filter(Boolean));
  eq('every cube name the SDK exports is on the facade or person-only', [cubeExports.length >= 10, cubeExports.filter((n) => !re.test(n) && !lists.includes(n))], [true, []]);
  eq('the facade has openCube, closeCube, cubeState, cubeKeys', ['openCube', 'closeCube', 'cubeState', 'cubeKeys'].every((n) => lists.includes(n)), true);
  const jst = fs.readFileSync(path.join(root, 'server/src/ui/js_theme.c'), 'utf8');
  const rules = [...jst.matchAll(/\{ "(cube[^"]*)", 0, (JST_\w+) \}/g)].map((m) => `${m[1]}=${m[2]}`);
  eq('js_theme.c: the facade\'s cube calls allowed, config never', rules,
    ['cube.available=JST_ALLOW', 'cube.state=JST_ALLOW', 'cube.open=JST_ALLOW', 'cube.close=JST_ALLOW', 'cube.snapshot=JST_ALLOW', 'cube.forget=JST_ALLOW', 'cube.background=JST_ALLOW']);
  eq('js_theme.c: no prefix rule "cube." (config stays denied)', /\{ "cube\.", /.test(jst), false);
}

// ---- every official theme declares what it follows (checked by hand in its code; docs/THEMES-GUIDE.md) ----
const WANT = {
  // (0.8.10) fullscreenDesktops: Flow's menu bar and Dock, Classic's and Luna's taskbars hide over a full-screen desktop
  // (0.8.10.3, #481) Flow and Classic opt into the custom accent, the active window's border and the widgets' colour
  default: ['accent', 'transparency', 'windowButtonSize', 'windowButtonSide', 'windowMenuTiling', 'snap', 'browserTabs', 'dock', 'menuBar', 'controlCenter', 'windowMenu', 'desktopIcons', 'fullscreenDesktops', 'dockClickMinimize', 'accentCustom', 'focusBorder', 'widgetColor'],
  classic: ['accent', 'transparency', 'windowButtonSize', 'windowButtonSide', 'windowMenuTiling', 'snap', 'browserTabs', 'taskbar', 'menuBar', 'windowMenu', 'desktopIcons', 'fullscreenDesktops', 'dockClickMinimize', 'accentCustom', 'focusBorder', 'widgetColor'],
  workspaces: ['accent', 'transparency', 'windowButtonSize', 'windowButtonSide', 'windowMenuTiling', 'snap', 'browserTabs', 'windowMenu', 'desktopIcons'],
  // Luna's surfaces are always opaque (tokens.js effects: false): no Transparency
  luna: ['accent', 'windowButtonSize', 'windowButtonSide', 'windowMenuTiling', 'snap', 'browserTabs', 'windowMenu', 'desktopIcons', 'fullscreenDesktops', 'dockClickMinimize'],
};
const SIDE = { default: 'left', classic: 'right', workspaces: 'right', luna: 'right' };
for (const [id, side] of Object.entries(SIDE)) {
  eq(`${id}: windowButtonsDefault`, cleanThemeMeta(JSON.parse(fs.readFileSync(path.join(root, 'themes', id, 'theme.json'), 'utf8')), id).windowButtonsDefault, side);
}
eq('windowButtonsDefault: only left or right', ['left', 'right', 'start', 1, undefined].map((v) => cleanThemeMeta({ windowButtonsDefault: v }).windowButtonsDefault),
  ['left', 'right', '', '', '']);
eq('galleryEntry keeps it', galleryEntry({ id: 'x', name: 'X', ...cleanThemeMeta({ windowButtonsDefault: 'left' }) }).windowButtonsDefault, 'left');
{
  const side = (v) => C.compile({ id: 'tt', files: Object.entries({ 'theme.json': JSON.stringify({ ...base, windowButtonsDefault: v }), 'index.jsx': 'export default 1;\n' })
    .map(([name, text]) => ({ name, size: text.length, text })) }).report.findings.filter((f) => f.rule === 'manifest.windowButtonsDefault').length;
  eq('themec: windowButtonsDefault left/right only', [side('left'), side('right'), side('start'), side(true)], [0, 0, 1, 1]);
}
for (const [id, want] of Object.entries(WANT)) {
  const raw = JSON.parse(fs.readFileSync(path.join(root, 'themes', id, 'theme.json'), 'utf8'));
  eq(`${id}: theme.json supports`, cleanThemeMeta(raw, id).supports, want);
  eq(`${id}: written in SUPPORTS order, nothing dropped`, raw.supports, want);
}

// ---- the hero's Preview: two pictures, opens on the mode in use, never a settings patch ----
eq('views', PREVIEW_VIEWS, ['dark', 'light']);
eq('opens on the mode in use', [previewView({ mode: 'light' }), previewView({ mode: 'dark' }), previewView({ mode: 'light', modeAuto: true }), previewView({}), previewView(null)],
  ['light', 'dark', 'light', 'dark', 'dark']);
// (ws186 QA) a style not in use opens on the mode it would show in once applied (themeModePatch): the one it was left in,
// else its theme.json "mode" (Luna: light), else the mode now; the style in use and Automatic: the mode now
{
  const luna = { id: 'luna', current: false, defaultMode: 'light' }, plain = { id: 'meridian', current: false, defaultMode: '' };
  eq('another style opens on its declared mode', [previewView({ mode: 'dark' }, luna), previewView({ mode: 'light' }, { ...luna, defaultMode: 'dark' })], ['light', 'dark']);
  eq('no declared mode: the mode now', [previewView({ mode: 'dark' }, plain), previewView({ mode: 'light' }, plain), previewView({ mode: 'light' }, {})], ['dark', 'light', 'light']);
  eq('the mode it was left in wins', [previewView({ mode: 'dark', themeModes: { luna: 'dark' } }, luna), previewView({ mode: 'dark', themeModes: { meridian: 'light' } }, plain),
    previewView({ mode: 'dark', themeModes: { luna: 'bogus' } }, luna), previewView({ mode: 'dark', themeModes: ['light'] }, luna)], ['dark', 'light', 'light', 'light']);
  eq('the style in use and Automatic: the mode now', [previewView({ mode: 'dark' }, { ...luna, current: true }), previewView({ mode: 'dark', modeAuto: true }, luna)], ['dark', 'dark']);
  // and it agrees with what applying it does
  const s = { mode: 'dark', themeModes: {} };
  eq('the same mode applying it gives', themeModePatch(s, 'default', luna).mode || s.mode, previewView(s, luna));
}
eq('a view is one picture, never the split', ['dark', 'light', 'split', 'auto', undefined].map((v) => heroHalves(previewMode(v))),
  [['dark'], ['light'], ['dark'], ['dark'], ['dark']]);
// Appearance.jsx: the Preview control only sets the page's state (no useSettings set, no modePatch in the hero)
{
  const src = fs.readFileSync(path.join(root, 'apps/settings/Appearance.jsx'), 'utf8');
  const hero = src.slice(src.indexOf('function Hero('), src.indexOf('// ---- install from a file'));
  eq('the hero never writes a setting', [/useSettings|modePatch|\bset\(/.test(hero), /onChange=\{onView\}/.test(hero), /settings\.appearance\.viewLabel/.test(hero)], [false, true, true]);
  eq('the Mode cards are still in the General tab', /function GeneralTab[\s\S]*?<ModeCards e=\{e\} \/>/.test(src), true);
}

// ---- the running theme (sdk/runningtheme.js): its id, its own side, whether the person may move its buttons ----
{
  globalThis.lord = { themes: { list: () => [{ id: 'meridian', current: true, meta: JSON.stringify({ community: true, supports: ['windowButtonSide'], windowButtonsDefault: 'right' }) }] } };
  const { runningTheme } = await import('../../sdk/runningtheme.js');
  const said = { declared: false, openers: ['altSpace'], linuxMenuRow: true };
  eq('running: Meridian, right, movable', runningTheme(), { id: 'meridian', buttonsDefault: 'right', followsSide: true, windowMenu: said, fullscreenDesktops: false, supports: ['windowButtonSide'], cube: false, background: '' });
  globalThis.lord = { themes: { list: () => [{ id: 'other', current: true, meta: '{}' }] } };
  eq('read once per session', runningTheme().id, 'meridian');
  const fresh = await import(`../../sdk/runningtheme.js?again`);
  eq('a theme that says nothing keeps its own side', fresh.runningTheme(), { id: 'other', buttonsDefault: '', followsSide: false, windowMenu: said, fullscreenDesktops: false, supports: null, cube: false, background: '' });
  // (0.8.10) full screen in its own desktop: an official theme that declares it; a community one never (no hooks)
  globalThis.lord = { themes: { list: () => [{ id: 'default', current: true, meta: JSON.stringify({ supports: ['menuBar', 'fullscreenDesktops'] }) }] } };
  eq('(0.8.10) an official theme declaring fullscreenDesktops', (await import(`../../sdk/runningtheme.js?fs`)).runningTheme().fullscreenDesktops, true);
  globalThis.lord = { themes: { list: () => [{ id: 'cc', current: true, meta: JSON.stringify({ community: true, supports: ['fullscreenDesktops'] }) }] } };
  eq('(0.8.10) a community theme declaring it stays in place', (await import(`../../sdk/runningtheme.js?fscommunity`)).runningTheme().fullscreenDesktops, false);
  globalThis.lord = { themes: { list: () => [{ id: 'menu', current: true, meta: JSON.stringify({ supports: ['windowMenu'], windowMenu: { opener: ['button'] } }) }] } };
  const wm = await import(`../../sdk/runningtheme.js?menu`);
  eq('(0.8.9.6.3) a theme that declares windowMenu', wm.runningTheme().windowMenu, { declared: true, openers: ['altSpace', 'button'], linuxMenuRow: false });
  // the desktop cube: any theme that lists it, community ones too since 2026-12-06 (lord-server's gate decides when)
  globalThis.lord = { themes: { list: () => [{ id: 'cube', current: true, meta: JSON.stringify({ supports: ['cube'] }) }] } };
  eq('(cube) an official theme with cube', (await import('../../sdk/runningtheme.js?cube')).runningTheme().cube, true);
  globalThis.lord = { themes: { list: () => [{ id: 'reef', current: true, user: true, meta: JSON.stringify({ supports: ['cube'] }) }] } };
  eq('(cube) an installed theme with cube', (await import('../../sdk/runningtheme.js?cubeuser')).runningTheme().cube, true);
  globalThis.lord = { themes: { list: () => [{ id: 'reef2', current: true, meta: JSON.stringify({ community: true, supports: ['cube'] }) }] } };
  eq('(cube) a community theme.json with cube', (await import('../../sdk/runningtheme.js?cubecomm')).runningTheme().cube, true);
  globalThis.lord = { themes: { list: () => [{ id: 'plain', current: true, user: true, meta: JSON.stringify({ supports: ['snap'] }) }] } };
  eq('(cube) a community theme without it', (await import('../../sdk/runningtheme.js?cubenone')).runningTheme().cube, false);
  globalThis.lord = undefined;
  const none = await import(`../../sdk/runningtheme.js?none`);
  eq('no lord.themes: the theme\'s code decides, the old choice counts', none.runningTheme(), { id: '', buttonsDefault: '', followsSide: true, windowMenu: said, fullscreenDesktops: false, supports: null, cube: false, background: '' });
  delete globalThis.lord;
}

console.log(`theme-supports-test: ${ok} ok${bad ? `, ${bad} FAILED` : ''}`);
process.exit(bad ? 1 : 0);
