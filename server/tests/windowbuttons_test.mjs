// The side of the title bar buttons (sdk/windowbuttons.js, issue #58). node server/tests/windowbuttons_test.mjs
import { WINDOW_BUTTON_SIDES, windowButtonsPref, buttonsAtStart, buttonOrder, gtkButtonLayout, WINDOW_BUTTON_SCREEN_SIDES, windowButtonsFor, windowButtonsShown, windowButtonsSidePatch, GTK_BUTTON_STYLES, gtkButtonStyle } from '../../sdk/windowbuttons.js';

let ok = 0;
const eq = (name, a, b) => { if (JSON.stringify(a) !== JSON.stringify(b)) { console.log(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); process.exitCode = 1; } else ok++; };

eq('choices', WINDOW_BUTTON_SIDES, ['auto', 'left', 'right']);
eq('nothing saved', windowButtonsPref({}), 'auto');
eq('no settings', windowButtonsPref(null), 'auto');
eq('left', windowButtonsPref({ windowButtons: 'left' }), 'left');
eq('right', windowButtonsPref({ windowButtons: 'right' }), 'right');
eq('anything else', windowButtonsPref({ windowButtons: 'top' }), 'auto');
eq('not a string', windowButtonsPref({ windowButtons: 1 }), 'auto');

// auto: each theme's own place, mirrored right to left by the engine as before
eq('Flow auto', buttonsAtStart('auto', true), true);
eq('Classic auto', buttonsAtStart('auto', false), false);
eq('Flow auto, right to left', buttonsAtStart('auto', true, true), true);
eq('Classic auto, right to left', buttonsAtStart('auto', false, true), false);
// left and right are the screen's sides: right to left, the row is mirrored, so the place in it is the other one
for (const theme of [true, false]) {
  eq(`left ${theme}`, buttonsAtStart('left', theme), true);
  eq(`right ${theme}`, buttonsAtStart('right', theme), false);
  eq(`left ${theme} rtl`, buttonsAtStart('left', theme, true), false);
  eq(`right ${theme} rtl`, buttonsAtStart('right', theme, true), true);
}

eq('at the start', buttonOrder(true), ['close', 'minimize', 'maximize']);
eq('at the end', buttonOrder(false), ['minimize', 'maximize', 'close']);
eq('close nearest the corner at the start', buttonOrder(true)[0], 'close');
eq('close nearest the corner at the end', buttonOrder(false).at(-1), 'close');

eq('GTK left', gtkButtonLayout('left', ':minimize,maximize,close'), 'close,minimize,maximize:');
eq('GTK right', gtkButtonLayout('right', 'close,minimize,maximize:'), ':minimize,maximize,close');
eq('GTK auto: the theme\'s', gtkButtonLayout('auto', ':minimize,maximize,close'), ':minimize,maximize,close');
eq('GTK auto without one', gtkButtonLayout('auto'), 'close,minimize,maximize:');

// ---- (0.8.9.6.3) per style: Style settings → Windows → Window buttons Left / Right ----
eq('screen sides', WINDOW_BUTTON_SCREEN_SIDES, ['left', 'right']);
eq('nothing chosen: the style\'s own place', windowButtonsFor({}, 'default'), 'auto');
eq('the old choice for every style (0.8.8.7) still counts', [windowButtonsFor({ windowButtons: 'right' }, 'default'), windowButtonsFor({ windowButtons: 'auto' }, 'classic')], ['right', 'auto']);
const per = { windowButtons: 'left', windowButtonsByTheme: { classic: 'right', luna: 'top', default: 'left' } };
eq('a style\'s own choice wins over the old one', [windowButtonsFor(per, 'classic'), windowButtonsFor(per, 'default')], ['right', 'left']);
eq('an invalid own choice falls back', windowButtonsFor(per, 'luna'), 'left');
eq('another style keeps the old one', windowButtonsFor(per, 'workspaces'), 'left');
eq('a style that doesn\'t let the person move them: its own place', windowButtonsFor(per, 'classic', false), 'auto');
eq('a bad store is ignored', [windowButtonsFor({ windowButtonsByTheme: ['left'] }, '0'), windowButtonsFor({ windowButtonsByTheme: null }, 'x')], ['auto', 'auto']);
eq('not from the prototype', windowButtonsFor({ windowButtonsByTheme: {} }, 'constructor'), 'auto');
// what Settings shows: the screen's side, whatever the reading direction
eq('Flow untouched: left; right to left: right', [windowButtonsShown('auto', true), windowButtonsShown('auto', true, true)], ['left', 'right']);
eq('Classic untouched: right; right to left: left', [windowButtonsShown('auto', false), windowButtonsShown('auto', false, true)], ['right', 'left']);
for (const own of [true, false]) for (const rtl of [false, true]) {
  eq(`chosen left (${own}, ${rtl})`, windowButtonsShown('left', own, rtl), 'left');
  eq(`chosen right (${own}, ${rtl})`, windowButtonsShown('right', own, rtl), 'right');
}
eq('the patch keeps the other styles', windowButtonsSidePatch(per, 'default', 'right'),
  { windowButtonsByTheme: { classic: 'right', luna: 'top', default: 'right' } });
eq('the patch from nothing', windowButtonsSidePatch({}, 'classic', 'left'), { windowButtonsByTheme: { classic: 'left' } });
eq('the patch takes only a side', windowButtonsSidePatch({}, 'classic', 'top'), { windowButtonsByTheme: { classic: 'left' } });
// the chain a frame uses: Flow chosen right → buttons at the end, minimize, maximize, close; GTK on the right
{
  const s = windowButtonsSidePatch({}, 'default', 'right');
  const pref = windowButtonsFor(s, 'default');
  eq('Flow right: the frame', [buttonsAtStart(pref, true), buttonOrder(buttonsAtStart(pref, true))], [false, ['minimize', 'maximize', 'close']]);
  eq('Flow right: GTK and browsers', gtkButtonLayout(pref), ':minimize,maximize,close');
  const c = windowButtonsFor(windowButtonsSidePatch(s, 'classic', 'left'), 'classic');
  eq('Classic left: the frame and GTK', [buttonsAtStart(c, false), gtkButtonLayout(c, ':minimize,maximize,close')], [true, 'close,minimize,maximize:']);
  eq('Flow keeps right after Classic moved', windowButtonsFor(windowButtonsSidePatch(s, 'classic', 'left'), 'default'), 'right');
}

// the look GTK apps' buttons get (lord-server picks Flat or LordOS by it, src/ui/gtktheme.h): only the known names
eq('GTK looks', GTK_BUTTON_STYLES, ['round', 'flat']);
eq('GTK look: flat', gtkButtonStyle('flat'), 'flat');
eq('GTK look: round', gtkButtonStyle('round'), 'round');
eq('GTK look: none (Flow, a community style that says nothing)', gtkButtonStyle(undefined), 'round');
for (const v of ['', 'Flat', 'glass', '../Flat', 42, null, ['flat'], { flat: 1 }])
  eq(`GTK look: unknown ${JSON.stringify(v)} is round`, gtkButtonStyle(v), 'round');
// the look and the side are separate: Flow moved right keeps its round look, Classic moved left keeps flat
{
  const s = windowButtonsSidePatch(windowButtonsSidePatch({}, 'default', 'right'), 'classic', 'left');
  eq('Flow right: round on the right', [gtkButtonLayout(windowButtonsFor(s, 'default')), gtkButtonStyle(undefined)], [':minimize,maximize,close', 'round']);
  eq('Classic left: flat on the left', [gtkButtonLayout(windowButtonsFor(s, 'classic'), ':minimize,maximize,close'), gtkButtonStyle('flat')], ['close,minimize,maximize:', 'flat']);
}

console.log(`${ok} window button checks passed`);
