// theme_mode_test.mjs — (0.8.9.6.3) the mode follows the theme (sdk/thememeta.js themeModePatch, used by themes.use):
// the theme being left keeps the mode it had, the new one gets its own remembered mode, else its theme.json "mode"
// (Luna: light), else the mode stays; Automatic changes nothing. Plain node, only the SDK's pure module.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { cleanThemeMeta, themeModePatch } from '../../sdk/thememeta.js';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
let n = 0, bad = 0;
const eq = (what, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${what}\n    got  ${g}\n    want ${w}`); }
};

eq('meta: light', cleanThemeMeta({ mode: 'light' }).defaultMode, 'light');
eq('meta: dark', cleanThemeMeta({ mode: 'dark' }).defaultMode, 'dark');
eq('meta: anything else is dropped', cleanThemeMeta({ mode: 'auto' }).defaultMode, '');
eq('meta: none', cleanThemeMeta({}).defaultMode, '');

const luna = { id: 'luna', defaultMode: 'light' }, flow = { id: 'default', defaultMode: '' }, classic = { id: 'classic', defaultMode: '' };
// someone in dark Flow picks Luna for the first time: light, and Flow remembers dark
eq('first time in Luna', themeModePatch({ mode: 'dark' }, 'default', luna), { themeModes: { default: 'dark' }, mode: 'light' });
// back to Flow: its dark comes back
eq('back to Flow', themeModePatch({ mode: 'light', themeModes: { default: 'dark' } }, 'luna', flow), { themeModes: { default: 'dark', luna: 'light' }, mode: 'dark' });
// the person chose dark in Luna: Luna keeps it next time
eq('Luna in dark, chosen', themeModePatch({ mode: 'dark', themeModes: { luna: 'dark' } }, 'default', luna), { themeModes: { luna: 'dark', default: 'dark' } });
// a theme with no mode of its own and none remembered: the mode stays
eq('Classic keeps the mode', themeModePatch({ mode: 'light' }, 'default', classic), { themeModes: { default: 'light' } });
// already light: Luna changes nothing but the memory
eq('already light', themeModePatch({ mode: 'light' }, 'default', luna), { themeModes: { default: 'light' } });
// Automatic: the sun decides in every theme
eq('automatic', themeModePatch({ mode: 'dark', modeAuto: true }, 'default', luna), {});
// junk in settings is dropped
eq('junk dropped', themeModePatch({ mode: 'dark', themeModes: { '../x': 'light', luna: 'pink', classic: 'light' } }, 'default', luna),
  { themeModes: { classic: 'light', default: 'dark' }, mode: 'light' });
eq('not an object', themeModePatch({ mode: 'dark', themeModes: ['light'] }, '', luna), { themeModes: {}, mode: 'light' });
eq('no settings', themeModePatch(null, '', luna), { themeModes: {}, mode: 'light' });

// the bundled Luna asks for light; the other official themes say nothing
const meta = (id) => cleanThemeMeta(JSON.parse(fs.readFileSync(path.join(root, 'themes', id, 'theme.json'), 'utf8')), id).defaultMode;
eq('Luna starts light', meta('luna'), 'light');
for (const id of ['default', 'classic', 'workspaces']) eq(`${id} has no mode of its own`, meta(id), '');

console.log(bad ? `theme-mode-test: ${bad} of ${n} failed` : `theme-mode-test: ${n} checks passed`);
process.exit(bad ? 1 : 0);
