// csd_lights_test.mjs — where a style draws its lights over a libadwaita window's (sdk/csdlights.js), and that the GTK 4
// sheet puts the app's own buttons at that same place (assets/gtk/LordOS/gtk-4.0/windowcontrols.css).
// Run: node tests/csd_lights_test.mjs
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { csdLightsPlace, CSD_LIGHT, CSD_GAP, CSD_INSET, CSD_BAR } from '../../sdk/csdlights.js';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
let ok = 0, bad = 0;
const check = (name, c) => { if (c) ok++; else { bad++; console.log(`FAIL ${name}`); } };
const win = (args, more = {}) => ({ id: 'linux#1', args: { surface: 1, csd: true, toolkit: 'adw', gtkSheet: 'round', ...args }, ...more });

const p = csdLightsPlace(win({}));
check('a libadwaita main window gets the lights', p && p.left === 14 && p.top === 17);
check('the right side: none', csdLightsPlace(win({}), { atStart: false }) === null);
check('right to left: none', csdLightsPlace(win({}), { rtl: true }) === null);
check('plain GTK 4: none', csdLightsPlace(win({ toolkit: 'gtk4' })) === null);
check('GTK 3: none', csdLightsPlace(win({ toolkit: 'gtk3' })) === null);
check('no toolkit: none', csdLightsPlace(win({ toolkit: undefined })) === null);
check('the theme\'s frame: none', csdLightsPlace(win({ csd: false })) === null);
// GTK 4 makes an xdg-dialog object for every toplevel: lord-server calls only a window with a parent or a modal one a
// dialog (wl.c emit_map), so its main window arrives with dialog false
check('GTK 4\'s main window (dialog object, not modal): covered', csdLightsPlace(win({ dialog: false })) !== null);
check('a modal dialog with no parent: none', csdLightsPlace(win({ dialog: true })) === null);
check('a dialog with its parent: none', csdLightsPlace(win({ dialog: true, parent: 'linux#0' })) === null);
check('a window with a parent: none', csdLightsPlace(win({ parent: 'linux#0' })) === null);
check('a modal window: none', csdLightsPlace(win({ dialog: true, modal: true })) === null);
// the app's buttons are LordOS's lights only while its GTK 4 loads LordOS's round sheet
check('the person\'s own gtk.css (no sheet): none', csdLightsPlace(win({ gtkSheet: undefined })) === null);
check('the flat sheet: none', csdLightsPlace(win({ gtkSheet: 'flat' })) === null);
check('fixed size: none', csdLightsPlace(win({ fixedLinux: true })) === null);
check('full screen: none', csdLightsPlace(win({}, { fullscreen: true })) === null);
check('picture in picture: none', csdLightsPlace(win({}, { pip: { x: 0 } })) === null);
check('no window: none', csdLightsPlace(null) === null && csdLightsPlace({}) === null);

// the sheet agrees with the numbers
const css = readFileSync(path.join(repo, 'assets/gtk/LordOS/gtk-4.0/windowcontrols.css'), 'utf8');
check('sheet: 13 px buttons', new RegExp(`min-width: ${CSD_LIGHT}px; min-height: ${CSD_LIGHT}px`).test(css));
check('sheet: 8 px apart', css.includes(`windowcontrols { border-spacing: ${CSD_GAP}px; }`));
check('sheet: 8 px in from the 6 px header bar padding', css.includes('windowcontrols.start { margin-left: 8px; }') && CSD_INSET === 6 + 8);
check('libadwaita header bar 47 px', CSD_BAR === 47);
check('sheet: Flow\'s colors', ['#ff5f57', '#febc2e', '#28c840'].every((c) => css.includes(c)));
// Flow's lights are the same size and gap
const flow = readFileSync(path.join(repo, 'themes/default/components/Window.jsx'), 'utf8');
check('Flow: 13 px lights', /const LIGHT = 13;/.test(flow));
check('Flow draws them over libadwaita windows', flow.includes('csdLightsPlace('));
// only the circles take the pointer over a libadwaita window's bar: the 8 px gaps (and the row around them) let a press
// through to the app's header bar, which drags the window
const overlay = flow.slice(flow.indexOf('{csdAt ? ('), flow.indexOf(') : null}', flow.indexOf('{csdAt ? (')));
check('Flow: the overlay\'s box lets the pointer through', /position: 'absolute', left: csdAt\.left[^}]*pointerEvents: 'box-none'/.test(overlay));
check('Flow: the overlay\'s lights pass their gaps', /<Lights [^>]*\bpassGaps\b/.test(overlay));
check('Flow: passGaps makes the row box-none', /passGaps \? \{ pointerEvents: 'box-none' \}/.test(flow));
const lightsFn = flow.slice(flow.indexOf('function Lights('), flow.indexOf('// fx: the minimize effect'));
const plain = lightsFn.slice(lightsFn.lastIndexOf('  return ('));
check('Flow: each circle still takes the pointer', !/style=\{circle\(l, \{ pointerEvents/.test(plain) && /onClick=\{\(\) => l\.act\(win\.id\)\}/.test(plain));
// every GTK 4 theme imports its sheet, and the user style sheet names them (gtktheme.h)
for (const [t, sheet] of [['LordOS', 'windowcontrols.css'], ['LordOS-dark', '../../LordOS/gtk-4.0/windowcontrols.css'],
  ['Flat', 'windowcontrols.css'], ['Flat-dark', '../../Flat/gtk-4.0/windowcontrols.css']]) {
  const g = readFileSync(path.join(repo, `assets/gtk/${t}/gtk-4.0/gtk.css`), 'utf8');
  check(`${t} imports its window controls`, g.includes(`@import url("${sheet}");`));
}
const h = readFileSync(path.join(repo, 'server/src/ui/gtktheme.h'), 'utf8');
check('gtktheme.h names both sheets', h.includes('/usr/share/themes/LordOS/gtk-4.0/windowcontrols.css') && h.includes('/usr/share/themes/Flat/gtk-4.0/windowcontrols.css'));
console.log(`csd-lights-test: ${ok} ok, ${bad} failed`);
process.exit(bad ? 1 : 0);
