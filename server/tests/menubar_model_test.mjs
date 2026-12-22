// What the bar shows (sdk/menubarmodel.js, issue #58): the choices' defaults, the settings patch, the outputs a sound
// panel offers and the month calendar's cells. node server/tests/menubar_model_test.mjs
import { barItemKey, MENUBAR_DEFAULTS, menuBarPrefs, menuBarPatch, cleanerItemShown, cleanerPanelAction, outputChoices, monthCells, monthWeeks, weekStartFor,
  menuBarEveryDisplay, barDisplays, hasBar, hiddenBars, maximizedOn, withBarStrip, BAR_HIDE_MODES, barHideMode, barHidePatch, BAR_DWELL_MS, BAR_PULL_PX, edgeDwells, edgePulled, displayIdFor, activeBarId, pinBar, focusDisplayId, panelLeft, inBar, insideDisplay,
  wifiBars, wifiTile, wifiTileView, backlightOf, backlightValue,
  BAR_PROTECTED, statusItemShown, savedBarOrder, barOrder, barOrderMove, barOrderReset, barLookPrefs, barLookPatch, fadeColor, barSurface, barStrip, shownStatusIds,
  netItemPatch, netItemHidden, netItemLines, netItemSideBySide } from '../../sdk/menubarmodel.js';
import { sharedTicker } from '../../sdk/ticker.js';

let ok = 0;
const eq = (name, a, b) => { if (JSON.stringify(a) !== JSON.stringify(b)) { console.log(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); process.exitCode = 1; } else ok++; };

// a settings.json from before 0.8.8.6 shows everything, as before
eq('no menuBar', menuBarPrefs({}), MENUBAR_DEFAULTS);
eq('null settings', menuBarPrefs(null), MENUBAR_DEFAULTS);
eq('menuBar not an object', menuBarPrefs({ menuBar: 'off' }), MENUBAR_DEFAULTS);
eq('one off', menuBarPrefs({ menuBar: { osk: false } }).osk, false);
eq('others stay on', menuBarPrefs({ menuBar: { osk: false } }).keyboard, true);
eq('only booleans count', menuBarPrefs({ menuBar: { bell: 0, calendar: 'no' } }).bell, true);
eq('unknown keys are dropped', Object.keys(menuBarPrefs({ menuBar: { foo: false } })), Object.keys(MENUBAR_DEFAULTS));

// the patch keeps the other choices and touches nothing else
eq('patch', menuBarPatch({ mode: 'dark', menuBar: { osk: false } }, 'keyboard', false), { menuBar: { osk: false, keyboard: false } });
eq('patch from nothing', menuBarPatch({}, 'ccWifi', false), { menuBar: { ccWifi: false } });
eq('patch unknown key', menuBarPatch({}, 'nope', false), {});
// the crown is Cleaner's own key, shared with Cleaner → Settings
eq('cleaner patch', menuBarPatch({ cleaner: { lastScan: 1 } }, 'cleaner', false), { cleaner: { lastScan: 1, menuItem: false } });
eq('cleaner shown by default', cleanerItemShown({}), true);
eq('cleaner hidden', cleanerItemShown({ cleaner: { menuItem: false } }), false);
// the panel's one entry point (issue #116)
eq('cleaner panel: no scan', cleanerPanelAction({}), { section: 'scan', label: 'cleaner.panel.open', note: 'cleaner.panel.noScan', size: 0 });
eq('cleaner panel: null settings', cleanerPanelAction(null).section, 'scan');
eq('cleaner panel: last scan', cleanerPanelAction({ cleaner: { lastScan: { allocated: 4096 } } }),
  { section: 'cleanup', label: 'cleaner.panel.freeUp', note: 'cleaner.panel.lastScan', size: 4096 });
eq('cleaner panel: scan that found nothing', cleanerPanelAction({ cleaner: { lastScan: { allocated: 0 } } }).section, 'scan');
eq('cleaner panel: junk size', cleanerPanelAction({ cleaner: { lastScan: { allocated: 'x' } } }).section, 'scan');

// ---- (GitHub #311) more items that can go, and the order of the ones that move ----
eq('search, battery and network are shown by default', [menuBarPrefs({}).search, menuBarPrefs({}).battery, menuBarPrefs({}).network], [true, true, true]);
eq('search off', menuBarPatch({}, 'search', false), { menuBar: { search: false } });
eq('a status item with a switch follows it', [statusItemShown({}, 'battery'), statusItemShown({ menuBar: { battery: false } }, 'battery'), statusItemShown({ menuBar: { network: false } }, 'network')], [true, false, false]);
eq('a status item without a switch is never hidden here', [statusItemShown({ menuBar: { cloud: false, 'tray:x': false } }, 'cloud'), statusItemShown({ menuBar: { clock: false } }, 'tray:x')], [true, true]);
eq('the protected items', BAR_PROTECTED, ['bar:privacy', 'bar:controlCenter', 'bar:clock']);
const known = ['keyboard', 'network', 'cleaner', 'battery', 'search', 'bell'];
eq('no saved order: null', [savedBarOrder({}), savedBarOrder(null), savedBarOrder({ menuBar: { order: 'bell' } }), savedBarOrder({ menuBar: { order: [] } })], [null, null, null, null]);
eq('a saved order is cleaned: strings once, never a protected id', savedBarOrder({ menuBar: { order: ['bell', 7, 'bell', 'bar:clock', '', 'bar:privacy', 'search', null, 'bar:controlCenter'] } }), ['bell', 'search']);
eq('a huge saved order is cut', savedBarOrder({ menuBar: { order: Array.from({ length: 500 }, (_, i) => `tray:${i}`) } }).length, 64);
eq('no saved order: the bar\'s own', barOrder(known, null), known);
eq('the saved ones first, the rest in the bar\'s order', barOrder(known, ['bell', 'battery']), ['bell', 'battery', 'keyboard', 'network', 'cleaner', 'search']);
eq('a saved item that is gone is skipped; a new one is appended', barOrder([...known, 'tray:new'], ['gone', 'search', 'keyboard']), ['search', 'keyboard', 'network', 'cleaner', 'battery', 'bell', 'tray:new']);
eq('a protected id never enters the order', barOrder(['bar:clock', 'keyboard', 'bar:privacy', 'bar:controlCenter', 'bell'], ['bar:clock', 'bell']), ['bell', 'keyboard']);
eq('known is cleaned too', barOrder(['a', 'a', 5, null, 'b'], null), ['a', 'b']);
eq('move up', barOrderMove({ mode: 'dark', menuBar: { osk: false } }, known, 'cleaner', -1), { menuBar: { osk: false, order: ['keyboard', 'cleaner', 'network', 'battery', 'search', 'bell'] } });
eq('move down from a saved order', barOrderMove({ menuBar: { order: ['bell', 'battery'] } }, known, 'bell', 1).menuBar.order, ['battery', 'bell', 'keyboard', 'network', 'cleaner', 'search']);
eq('no move at the ends, for an unknown or a protected id', [barOrderMove({}, known, 'keyboard', -1), barOrderMove({}, known, 'bell', 1), barOrderMove({}, known, 'nope', 1), barOrderMove({}, known, 'bar:clock', -1)], [{}, {}, {}, {}]);
const reg = [{ id: 'network' }, { id: 'cleaner' }, { id: 'battery' }, { id: 'tray:a' }, { id: 'clock' }];
eq('status items: the registered order; the alarms\' item, registered as clock, is one of them', shownStatusIds(reg, {}), ['network', 'cleaner', 'battery', 'tray:a', 'clock']);
eq('status items: one switched off is left out, the person\'s order for the rest', shownStatusIds(reg, { menuBar: { battery: false, order: ['tray:a', 'bell', 'network'] } }), ['tray:a', 'network', 'cleaner', 'clock']);
eq('status items: junk registry', shownStatusIds([null, {}, { id: 7 }, { id: 'x' }], {}), ['x']);
eq('reset order keeps every other choice', barOrderReset({ menuBar: { osk: false, order: ['bell'], opacity: 40 } }), { menuBar: { osk: false, opacity: 40 } });
eq('reset from nothing', barOrderReset({}), { menuBar: {} });

// ---- (GitHub #313) the bar's opacity ----
eq('the default look: 100 %, no usual-look switch, the style\'s text', barLookPrefs({}), { opacity: 100, solidCovered: false, text: 'auto' });
eq('junk is the default', barLookPrefs({ menuBar: { opacity: '0', solidCovered: 1, text: 'pink' } }), { opacity: 100, solidCovered: false, text: 'auto' });
eq('out of range is the default', [barLookPrefs({ menuBar: { opacity: -1 } }).opacity, barLookPrefs({ menuBar: { opacity: 101 } }).opacity, barLookPrefs({ menuBar: { opacity: NaN } }).opacity], [100, 100, 100]);
eq('a choice', barLookPrefs({ menuBar: { opacity: 0, solidCovered: true, text: 'light' } }), { opacity: 0, solidCovered: true, text: 'light' });
eq('patches keep the other choices', barLookPatch({ menuBar: { bell: false } }, 'opacity', 37.4), { menuBar: { bell: false, opacity: 37 } });
eq('bad patches change nothing', [barLookPatch({}, 'opacity', 140), barLookPatch({}, 'opacity', 'x'), barLookPatch({}, 'text', 'pink'), barLookPatch({}, 'nope', 1)], [{}, {}, {}, {}]);
eq('text and the switch', [barLookPatch({}, 'text', 'dark'), barLookPatch({}, 'solidCovered', true)], [{ menuBar: { text: 'dark' } }, { menuBar: { solidCovered: true } }]);
eq('the bar\'s choices and its items live together', menuBarPrefs({ menuBar: { opacity: 20, order: ['bell'], bell: false } }).bell, false);
eq('fade: rgba', fadeColor('rgba(24,24,30,0.42)', 0.5), 'rgba(24,24,30,0.21)');
eq('fade: hex, short hex, hex with alpha, rgb', [fadeColor('#1c1c22', 0.5), fadeColor('#fff', 0.25), fadeColor('#ffffff80', 0.5), fadeColor('rgb(1, 2, 3)', 0.1)],
  ['rgba(28,28,34,0.5)', 'rgba(255,255,255,0.25)', 'rgba(255,255,255,0.251)', 'rgba(1,2,3,0.1)']);
eq('fade: 0 is transparent, 1 is untouched, an unknown notation is left alone', [fadeColor('#123456', 0), fadeColor('weird', 0), fadeColor('#123456', 1), fadeColor('linear-gradient(red, blue)', 0.5)],
  ['transparent', 'transparent', '#123456', 'linear-gradient(red, blue)']);
const base = { bg: 'rgba(24,24,30,0.42)', blur: 24, text: '#f5f5f7', textDim: 'rgba(245,245,247,0.55)', hover: 'rgba(255,255,255,0.16)' };
const usual = { ...base, clear: false };
eq('100 %: the style\'s own bar', barSurface(base, barLookPrefs({})), usual);
eq('no prefs: the style\'s own bar', barSurface(base, null), usual);
eq('Transparency off: the solid bar wins', barSurface(base, { opacity: 0, solidCovered: false, text: 'light' }, { effects: false }), usual);
eq('0 %: no fill, no blur', barSurface(base, { opacity: 0, solidCovered: false, text: 'auto' }), { ...base, bg: 'transparent', blur: 0, clear: true });
eq('50 %: half the fill and the blur', barSurface(base, { opacity: 50, solidCovered: false, text: 'auto' }), { ...base, bg: 'rgba(24,24,30,0.21)', blur: 12, clear: true });
eq('a blur under one pixel is none', barSurface({ ...base, blur: 24 }, { opacity: 2, solidCovered: false, text: 'auto' }).blur, 0);
eq('a window at the bar brings the usual look back when asked', barSurface(base, { opacity: 0, solidCovered: true, text: 'dark' }, { covered: true }), usual);
eq('…and only then', [barSurface(base, { opacity: 0, solidCovered: false, text: 'auto' }, { covered: true }).clear, barSurface(base, { opacity: 0, solidCovered: true, text: 'auto' }, { covered: false }).clear], [true, true]);
eq('light text', barSurface(base, { opacity: 10, solidCovered: false, text: 'light' }).text, '#ffffff');
eq('dark text, its dim and its hover', (({ text, textDim, hover }) => ({ text, textDim, hover }))(barSurface(base, { opacity: 10, solidCovered: false, text: 'dark' })),
  { text: '#1d1d1f', textDim: 'rgba(29,29,31,0.55)', hover: 'rgba(0,0,0,0.12)' });
eq('the tone is for a thinned bar only', barSurface(base, { opacity: 100, solidCovered: false, text: 'light' }).text, '#f5f5f7');
eq('the bar\'s strip: its height and the two pixels under it', barStrip({ x: 1920, y: 0, w: 2560, h: 1440 }, 28), { x0: 1920, x1: 4480, y0: 0, y1: 30 });
eq('no strip without a display or a height', [barStrip(null, 28), barStrip({ x: 0, y: 0, w: 1, h: 1 }, 0)], [null, null]);

// outputs: the default one marked, the description as the label
const st = { sinks: [
  { index: 31, name: 'alsa_output.pci.analog', description: 'Built-in Audio', default: false, level: 0.4 },
  { index: 52, name: 'bluez_output.AA_BB', description: 'Headset', default: true, level: 0.8 },
  { index: 60, name: 'hdmi', description: '', default: false },
] };
eq('outputs', outputChoices(st), [
  { index: 31, name: 'alsa_output.pci.analog', label: 'Built-in Audio', default: false },
  { index: 52, name: 'bluez_output.AA_BB', label: 'Headset', default: true },
  { index: 60, name: 'hdmi', label: 'hdmi', default: false },
]);
eq('no default said: the first', outputChoices({ sinks: [{ index: 1, name: 'a' }, { index: 2, name: 'b' }] }).map((x) => x.default), [true, false]);
eq('no sound', outputChoices({ connected: false }), []);

// month cells: November 2026 starts on a Sunday and has 30 days
const nov = monthCells(2026, 10, 0);
eq('sunday first: no lead', nov.slice(0, 2), [1, 2]);
eq('whole weeks', nov.length % 7, 0);
eq('30 days', nov.filter(Boolean).length, 30);
const novMon = monthCells(2026, 10, 1);
eq('monday first: six blanks', novMon.slice(0, 7), [null, null, null, null, null, null, 1]);
eq('february 2028 (leap)', monthCells(2028, 1, 1).filter(Boolean).length, 29);
// a week per row (#197): every row has seven cells, and together they are monthCells
for (const [y, m, f] of [[2026, 10, 0], [2026, 10, 1], [2028, 1, 1], [2026, 1, 0], [2027, 7, 1]]) {
  const w = monthWeeks(y, m, f);
  eq(`weeks of seven ${y}-${m + 1} first ${f}`, w.every((r) => r.length === 7), true);
  eq(`weeks are the cells ${y}-${m + 1} first ${f}`, w.flat(), monthCells(y, m, f));
}
eq('november 2026 from Monday: six weeks', monthWeeks(2026, 10, 1).length, 6);
eq('february 2026 from Sunday: four weeks', monthWeeks(2026, 1, 0).length, 4);
eq('week start en', weekStartFor('en-US'), 0);
eq('week start es', weekStartFor('es'), 1);
eq('week start unknown', weekStartFor(undefined), 0);

// ---- a bar on every display (0.8.8.6) ----
// three monitors side by side, the main one in the middle (as on the maintainer's RX 580)
const L = { id: 41, x: 0, y: 0, w: 1920, h: 1080 }, M = { id: 42, x: 1920, y: 0, w: 2560, h: 1440, main: true }, R = { id: 43, x: 4480, y: 0, w: 1920, h: 1080 };
const three = [L, M, R];
eq('every display: on without the key', menuBarEveryDisplay({}), true);
eq('every display: on without settings', menuBarEveryDisplay(null), true);
eq('every display: kept on', menuBarEveryDisplay({ menuBarAllDisplays: true }), true);
eq('every display: the user turned it off', menuBarEveryDisplay({ menuBarAllDisplays: false }), false);
eq('every display: patch', menuBarPatch({ menuBar: { osk: false } }, 'everyDisplay', false), { menuBarAllDisplays: false });
eq('bars: every display', barDisplays(three, true, false).map((d) => d.id), [41, 42, 43]);
eq('bars: off, the main one', barDisplays(three, false, false).map((d) => d.id), [42]);
eq('bars: mirrored, one', barDisplays(three, true, true).map((d) => d.id), [42]);
eq('bars: no main flag, the first', barDisplays([{ id: 1, x: 0, y: 0, w: 10, h: 10 }, { id: 2, x: 10, y: 0, w: 10, h: 10 }], false, false).map((d) => d.id), [1]);
eq('bars: no displays', barDisplays([], true, false), []);
eq('hasBar: secondary, on', hasBar(L, true, false), true);
eq('hasBar: secondary, off', hasBar(L, false, false), false);
eq('hasBar: main, off', hasBar(M, false, false), true);
eq('hasBar: secondary, mirrored', hasBar(R, true, true), false);

// ---- the bar hidden over a maximized window (settings.menuBar.hide) ----
eq('hide mode: never by default', [barHideMode({}), barHideMode(null), barHideMode({ menuBar: {} })], ['never', 'never', 'never']);
eq('hide mode: maximized', barHideMode({ menuBar: { hide: 'maximized' } }), 'maximized');
eq('hide mode: an unknown word, a boolean, the old switch: never', [barHideMode({ menuBar: { hide: 'always' } }), barHideMode({ menuBar: { hide: true } }), barHideMode({ menuBar: { autohide: true } })], ['never', 'never', 'never']);
eq('hide mode: the modes', BAR_HIDE_MODES, ['never', 'maximized']);
eq('hide patch: keeps the rest', barHidePatch({ menuBar: { osk: false } }, 'maximized'), { menuBar: { osk: false, hide: 'maximized' } });
eq('hide patch: an unknown mode is never', barHidePatch({}, 'sometimes'), { menuBar: { hide: 'never' } });
eq('the mode is not one of the bar\'s switches', ['hide' in menuBarPrefs({ menuBar: { hide: 'maximized' } }), 'autohide' in MENUBAR_DEFAULTS, menuBarPatch({}, 'hide', true)], [false, false, {}]);
// a maximized window on the right display (its own frame there), a floating one on the main display
const maxR = { id: 'chrome', x: 4600, y: 100, w: 1200, h: 800, maximized: true, desktop: 1 };
const floatM = { id: 'files', x: 2000, y: 0, w: 800, h: 600, desktop: 1 };
eq('maximizedOn: on its display', maximizedOn([maxR, floatM], 1, three, 43), true);
eq('maximizedOn: not on the others', [maximizedOn([maxR, floatM], 1, three, 41), maximizedOn([maxR, floatM], 1, three, 42)], [false, false]);
eq('maximizedOn: minimized', maximizedOn([{ ...maxR, minimized: true }], 1, three, 43), false);
eq('maximizedOn: on a desktop not in view', maximizedOn([{ ...maxR, desktop: 2 }], 1, three, 43), false);
eq('maximizedOn: no desktop is the first', maximizedOn([{ ...maxR, desktop: undefined }], 1, three, 43), true);
eq('maximizedOn: full screen (the SDK draws it above everything)', maximizedOn([{ ...maxR, fullscreen: true }], 1, three, 43), false);
eq('maximizedOn: picture-in-picture', maximizedOn([{ ...maxR, pip: { x: 0, y: 0, w: 10, h: 10 } }], 1, three, 43), false);
eq('maximizedOn: its display is the one holding most of its own frame', maximizedOn([{ ...maxR, x: 4300, w: 1000 }], 1, three, 43), true);
eq('maximizedOn: a broken list', [maximizedOn(null, 1, three, 43), maximizedOn([null, {}], 1, three, 43)], [false, false]);
// strips: every display has a top bar of 28 px that hides; or only the main one (bars on every display off)
const top28 = () => ({ edge: 'top', size: 28 });
const mainOnly = (d) => (d.main ? top28() : null);
const maxM = { ...maxR, id: 'term', x: 2100 };
eq('hidden bars: the maximized window\'s display alone', hiddenBars(three, top28, [maxR, floatM], 1), [43]);
eq('hidden bars: no maximized window, none', hiddenBars(three, top28, [floatM], 1), []);
eq('hidden bars: no windows at all', hiddenBars(three, top28, [], 1), []);
eq('hidden bars: two displays', hiddenBars(three, top28, [maxR, maxM], 1), [42, 43]);
eq('hidden bars: a display without a bar hides none', hiddenBars(three, mainOnly, [maxR, maxM], 1), [42]);
eq('hidden bars: the theme hides nothing (mode never: no strip)', hiddenBars(three, () => null, [maxR, maxM], 1), []);
eq('hidden bars: no strips function', hiddenBars(three, null, [maxR], 1), []);
eq('hidden bars: minimized, restored, another desktop give the bar back', [hiddenBars(three, top28, [{ ...maxR, minimized: true }], 1), hiddenBars(three, top28, [{ ...maxR, maximized: false }], 1), hiddenBars(three, top28, [maxR], 2)], [[], [], []]);
eq('hidden bars: the Overview shows every bar', hiddenBars(three, top28, [maxR, maxM], 1, true), []);
eq('hidden bars: no displays', hiddenBars(null, top28, [maxR], 1), []);
eq('hidden bars: a strip of no size', hiddenBars(three, () => ({ edge: 'top', size: 0 }), [maxR], 1), []);
const wa = { x: 1920, y: 28, w: 2560, h: 1332 };
eq('max area: the top strip is added above', withBarStrip(wa, top28()), { x: 1920, y: 0, w: 2560, h: 1360 });
eq('max area: a bottom, left and right strip', [withBarStrip(wa, { edge: 'bottom', size: 40 }), withBarStrip(wa, { edge: 'left', size: 40 }), withBarStrip(wa, { edge: 'right', size: 40 })],
  [{ x: 1920, y: 28, w: 2560, h: 1372 }, { x: 1880, y: 28, w: 2600, h: 1332 }, { x: 1920, y: 28, w: 2600, h: 1332 }]);
eq('max area: no strip, the work area itself', [withBarStrip(wa, null) === wa, withBarStrip(wa, { edge: 'top', size: 0 }) === wa, withBarStrip(wa, { edge: 'up', size: 9 }) === wa], [true, true, true]);
// bringing it back: the dwell is longer than the Dock's 120 ms; a press never dwells; a press begun on the edge and pulled does
eq('reveal: the dwell and the pull', [BAR_DWELL_MS >= 350, BAR_PULL_PX], [true, 16]);
eq('reveal: resting on the edge dwells', edgeDwells(true, false, false), true);
eq('reveal: not off the edge, with a button down, or while a window is dragged there', [edgeDwells(false, false, false), edgeDwells(true, true, false), edgeDwells(true, false, true)], [false, false, false]);
eq('reveal: a press begun on the edge and pulled 16 px', [edgePulled(true, 16), edgePulled(true, 15), edgePulled(false, 200)], [true, false, false]);

eq('displayIdFor: inside the right one', displayIdFor(three, { x: 4600, y: 100, w: 800, h: 600 }), 43);
eq('displayIdFor: spanning, the bigger part', displayIdFor(three, { x: 1500, y: 100, w: 1000, h: 600 }), 42);
eq('displayIdFor: off every display, the nearest', displayIdFor(three, { x: 7000, y: 100, w: 100, h: 100 }), 43);
eq('displayIdFor: no rect, the main', displayIdFor(three, null), 42);
eq('focusDisplayId: none, the main', focusDisplayId(three, null), 42);

const bars = barDisplays(three, true, false);
const onRight = { id: 'files', rect: { x: 4600, y: 40, w: 900, h: 700 } };
eq('lit: the focused window\'s display', activeBarId(three, bars, onRight, null), 43);
eq('lit: nothing focused, the main', activeBarId(three, bars, null, null), 42);
eq('lit: only the main bar', activeBarId(three, barDisplays(three, false, false), onRight, null), 42);
const pin = pinBar(three, onRight, 41);
eq('pin: what it keeps', pin, { display: 41, focus: 'files', from: 43 });
eq('lit: the dimmed bar the user clicked', activeBarId(three, bars, onRight, pin), 41);
eq('lit: stale pin after the focus moves', activeBarId(three, bars, { id: 'terminal', rect: onRight.rect }, pin), 43);
eq('lit: stale pin after the window moves', activeBarId(three, bars, { id: 'files', rect: { x: 2000, y: 40, w: 900, h: 700 } }, pin), 42);
eq('lit: pin on an unplugged display', activeBarId(three, [L, M].filter((d) => d.id !== 41), onRight, pin), 42);
eq('lit: pin with nothing focused', activeBarId(three, bars, null, pinBar(three, null, 43)), 43);
eq('lit: no bars', activeBarId(three, [], onRight, null), null);

// panels under the item that opened them, inside that display
eq('panel: under an item on the right half', panelLeft([4480 + 1700, 60], 320, R), 4480 + 1760 - 320);
eq('panel: under an item on the left half', panelLeft([200, 40], 320, R), 4480 + 10);
eq('panel: an item near the right edge stays inside', panelLeft([6380, 20], 340, R), 4480 + 1920 - 340 - 10);
eq('panel: an item on the left display stays inside it', panelLeft([1880, 40], 340, L), 1920 - 340 - 10);
eq('panel: no item, the right edge as before', panelLeft(null, 320, M), 1920 + 2560 - 330);
eq('panel: wider than the display', panelLeft([10, 10], 2000, L), 10);
eq('panel: no area', panelLeft([10, 10], 300, null), null);
eq('inBar: on that bar', inBar(4500, 10, R, 28), true);
eq('inBar: below it', inBar(4500, 28, R, 28), false);
eq('inBar: another display\'s bar', inBar(100, 10, R, 28), false);
eq('menu: inside its display at the right edge', insideDisplay(1900, 30, 260, 300, L), { x: 1920 - 260 - 4, y: 30 });
eq('menu: taller than the display', insideDisplay(10, 500, 200, 2000, L), { x: 10, y: 4 });
eq('menu: no display', insideDisplay(5, 6, 1, 1, null), { x: 5, y: 6 });

// one timer for every bar's clock
{
  const live = new Set();
  let made = 0;
  const realSet = globalThis.setInterval, realClear = globalThis.clearInterval;
  globalThis.setInterval = () => { made++; const id = { n: made }; live.add(id); return id; };
  globalThis.clearInterval = (id) => { live.delete(id); };
  let n = 0;
  const tk = sharedTicker(() => `t${n}`, 1000);
  eq('ticker: read lazily', n === 0 && tk.get() === 't0', true);
  eq('ticker: no timer before a subscriber', tk.running(), false);
  let calls = 0;
  const offs = [1, 2, 3].map(() => tk.subscribe(() => { calls++; }));
  eq('ticker: three bars, one timer', [made, live.size], [1, 1]);
  n = 1;
  offs.slice(0, 2).forEach((f) => f());
  eq('ticker: still running with one bar', tk.running(), true);
  offs[2]();
  offs[2]();                                 // unsubscribing twice is harmless
  eq('ticker: stopped with no bars', [tk.running(), live.size], [false, 0]);
  const off = tk.subscribe(() => { calls++; });
  eq('ticker: a new bar reads the value at once', tk.get(), 't1');
  off();
  globalThis.setInterval = realSet; globalThis.clearInterval = realClear;
}
{
  // the change notification, with real timers
  let v = 0;
  const tk = sharedTicker(() => v, 5);
  const seen = [];
  const a = tk.subscribe(() => seen.push('a')), b = tk.subscribe(() => seen.push('b'));
  v = 1;
  await new Promise((res) => setTimeout(res, 30));
  a(); b();
  eq('ticker: every bar hears a change once', seen.slice(0, 2), ['a', 'b']);
  eq('ticker: unchanged values notify nobody', seen.length, 2);
}

// ---- the Control Center (issue #114) ----
// the new tiles and Log Out are there unless turned off: a settings.json from before shows the same panel plus the
// new tiles, so no migration
for (const k of ['ccDnd', 'ccNight', 'ccBrightness', 'ccLogout', 'ccSystem', 'ccMedia']) eq(`${k} on by default`, menuBarPrefs({})[k], true);
eq('Log Out can be hidden', menuBarPrefs({ menuBar: { ccLogout: false } }).ccLogout, false);
eq('hiding Log Out keeps the metrics', menuBarPrefs({ menuBar: { ccLogout: false } }).ccSystem, true);
eq('#295: Now Playing can be hidden', menuBarPrefs({ menuBar: { ccMedia: false } }).ccMedia, false);
eq('Log Out patch', menuBarPatch({ menuBar: { ccSystem: false } }, 'ccLogout', false), { menuBar: { ccSystem: false, ccLogout: false } });
// the Wi-Fi bars, the steps of Settings → Network → Wi-Fi
eq('wifi bars', [-40, -55, -56, -67, -68, -78, -79, -95].map(wifiBars), [4, 4, 3, 3, 2, 2, 1, 1]);
eq('no reading: all bars', [undefined, null, NaN, '-50'].map(wifiBars), [4, 4, 4, 4]);
// the Wi-Fi tile (#192): which radio, on or off, the network's name and the bars
const v4 = [{ family: 4, scope: 'global', address: '192.168.1.20' }];
const eth = { name: 'enp3s0', type: 'ethernet', up: true, addresses: v4 };
eq('no radio: no tile', [wifiTile([]), wifiTile([eth]), wifiTile(null), wifiTile(undefined)], [null, null, null, null]);
eq('connected', wifiTile([eth, { name: 'wlan0', type: 'wifi', up: true, managed: 'lordos', addresses: v4, signal: -60, ssid: 'Casa' }]),
  { name: 'wlan0', on: true, connected: true, ssid: 'Casa', bars: 3, canSwitch: true });
eq('on, not connected', wifiTile([{ name: 'wlan0', type: 'wifi', up: true, addresses: [{ family: 6, scope: 'link' }], signal: -40, ssid: 'Old' }]),
  { name: 'wlan0', on: true, connected: false, ssid: null, bars: 0, canSwitch: true });
eq('off', wifiTile([{ name: 'wlan0', type: 'wifi', up: false, addresses: v4, ssid: 'Casa' }]),
  { name: 'wlan0', on: false, connected: false, ssid: null, bars: 0, canSwitch: true });
eq('connected without a name (an older lord-server)', wifiTile([{ name: 'wlan0', type: 'wifi', up: true, addresses: v4 }]),
  { name: 'wlan0', on: true, connected: true, ssid: null, bars: 4, canSwitch: true });
eq('an empty name is no name', wifiTile([{ name: 'wlan0', type: 'wifi', up: true, addresses: v4, ssid: '' }]).ssid, null);
eq('the connected radio wins', wifiTile([{ name: 'wlan0', type: 'wifi', up: true, addresses: [] }, { name: 'wlan1', type: 'wifi', up: true, addresses: v4 }]).name, 'wlan1');
eq('then one that is on', wifiTile([{ name: 'wlan0', type: 'wifi', up: false, addresses: [] }, { name: 'wlan1', type: 'wifi', up: true, addresses: [] }]).name, 'wlan1');
eq('all off: the first', wifiTile([{ name: 'wlan0', type: 'wifi', up: false }, { name: 'wlan1', type: 'wifi', up: false }]).name, 'wlan0');
eq('the system manages it: no switch', wifiTile([{ name: 'wlan0', type: 'wifi', up: true, managed: 'system', addresses: v4 }]).canSwitch, false);
eq('a broken entry is skipped', wifiTile([null, { type: 'wifi' }, { name: 'wlan0', type: 'wifi', up: true, addresses: 'x' }]),
  { name: 'wlan0', on: true, connected: false, ssid: null, bars: 0, canSwitch: true });
// what it shows: the network's name, or why there is none; the state asked for while the helper works
const wOn = { name: 'wlan0', on: true, connected: true, ssid: 'Casa', bars: 3, canSwitch: true };
eq('view: connected', wifiTileView(wOn), { on: true, busy: false, ssid: 'Casa', key: null, bars: 3, dim: false });
eq('view: connected, no name', wifiTileView({ ...wOn, ssid: null }), { on: true, busy: false, ssid: null, key: 'shell.cc.connected', bars: 3, dim: false });
eq('view: on, not connected', wifiTileView({ ...wOn, connected: false, ssid: null, bars: 0 }), { on: true, busy: false, ssid: null, key: 'shell.cc.notConnected', bars: 0, dim: true });
eq('view: off', wifiTileView({ ...wOn, on: false, connected: false }), { on: false, busy: false, ssid: null, key: 'shell.cc.off', bars: 0, dim: true });
eq('view: turning off', wifiTileView(wOn, false), { on: false, busy: true, ssid: null, key: 'shell.cc.off', bars: 0, dim: true });
eq('view: turning on', wifiTileView({ ...wOn, on: false, connected: false }, true), { on: true, busy: true, ssid: null, key: 'shell.cc.on', bars: 0, dim: true });
eq('view: no tile', wifiTileView(null), { on: false, busy: false, ssid: null, key: 'shell.cc.off', bars: 0, dim: true });
// the brightness slider: only with a backlight, never at 0
eq('no displays', backlightOf(null), null);
eq('no backlight (a desktop, a VM)', backlightOf({ outputs: [], backlight: [] }), null);
eq('a broken entry is skipped', backlightOf({ backlight: [{ name: 'x', value: 3, max: 0 }, { name: 'intel_backlight', value: 400, max: 1000 }] }),
  { name: 'intel_backlight', value: 400, max: 1000 });
eq('a value out of range is kept inside', backlightOf({ backlight: [{ name: 'a', value: 5000, max: 255 }] }).value, 255);
eq('slider to value', [backlightValue(0.5, 1000), backlightValue(1, 255), backlightValue(2, 255)], [500, 255, 255]);
eq('never 0', [backlightValue(0, 1000), backlightValue(-1, 7), backlightValue(0.0001, 100)], [1, 1, 1]);
eq('no max: nothing', backlightValue(0.5, 0), 0);
// (GitHub #476) the network activity item: Privacy's switch turns Desktop & Dock's Network on too
eq('on, Network already on: only the monitor key', netItemPatch({ monitor: { geo: false } }, true), { monitor: { geo: false, menuItem: true } });
eq('on, Network off: both, the other choices kept', netItemPatch({ monitor: { history: true }, menuBar: { network: false, bell: false } }, true),
  { monitor: { history: true, menuItem: true }, menuBar: { network: true, bell: false } });
eq('off: Network stays as it is', netItemPatch({ monitor: { menuItem: true }, menuBar: { network: true } }, false), { monitor: { menuItem: false } });
eq('off with Network off: not touched', netItemPatch({ menuBar: { network: false } }, false), { monitor: { menuItem: false } });
eq('no settings', netItemPatch(null, true), { monitor: { menuItem: true } });
eq('hidden: on in Privacy, Network off', netItemHidden({ monitor: { menuItem: true }, menuBar: { network: false } }), true);
eq('not hidden: Network on (the default)', netItemHidden({ monitor: { menuItem: true } }), false);
eq('not hidden: the item is off anyway', netItemHidden({ menuBar: { network: false } }), false);
eq('not hidden: no settings', netItemHidden(undefined), false);
eq('stacked by default', netItemSideBySide({ monitor: { menuItem: true } }), false);
eq('side by side when chosen', netItemSideBySide({ monitor: { menuSideBySide: true } }), true);
eq('lines stacked', netItemLines({ rx: '340K', tx: '12K' }, false), ['↑12K', '↓340K']);
eq('lines side by side', netItemLines({ rx: '1.2M', tx: '0' }, true), ['↑0 ↓1.2M']);
eq('lines with nothing yet', netItemLines(null, false), ['↑0', '↓0']);

// QA 0.8.10.3 R6: the Android item's name in Settings' order list was a raw key
eq('Android has a name', barItemKey('android'), 'settings.section.android');
eq('the ones with a switch', barItemKey('backup'), 'settings.dock.menubar.backup');
eq('cloud and the alarms', [barItemKey('cloud'), barItemKey('clock')], ['settings.section.cloud', 'clock.tab.alarms']);
eq('an unknown item has no key', [barItemKey('nope'), barItemKey('toString'), barItemKey('app:x')], [null, null, null]);

console.log(`menubar-model-test: ${ok} ok`);
