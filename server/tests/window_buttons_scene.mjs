// window_buttons_scene.mjs — (0.8.10) the Small button size, Title bar height and the tiling menu on the maximize
// button, in each official theme's real tree, run by tests/workspaces_test.mjs:
// node tests/workspaces_test.mjs window_buttons_scene.mjs <default|classic|workspaces|luna>.
// The four sizes draw a bar of the size's height with three named buttons whose boxes fit in it, and the theme's chrome
// tells the window manager; Title bar height sets the bar alone, held to the size's range (minimum, default, maximum,
// and again when the size changes); resting the pointer on the maximize button, a long press or a right click opens
// the SDK's menu with named entries, a plain click does what it did (with the menu open too), nothing opens while a
// window is dragged or a button is held, and the switch takes the menu away. The stub has no catalogs: a label is its
// locale key. Prints "ok <name>" or "FAIL <name> <detail>".
const React = (await import('react')).default;
const rt = await import('@lordos/runtime');
const sdk = await import('@lordos/sdk');
const { HOVER_MS, PRESS_MS, LEAVE_MS } = await import('../../sdk/maximizemenumodel.js');
const theme = globalThis.__themeUnderTest;
if (theme === 'default') await import('../../themes/default/index.jsx');
else if (theme === 'classic') await import('../../themes/classic/index.jsx');
else if (theme === 'luna') await import('../../themes/luna/index.jsx');
else await import('../../themes/workspaces/index.jsx');
const { layouts } = globalThis.__lordTest;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 5)); for (let i = 0; i < 10; i++) await new Promise((res) => setImmediate(res)); };
const wait = async (ms) => { await new Promise((res) => setTimeout(res, ms)); await flush(); };
const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${name}` : `FAIL ${name} got ${g}, want ${w}`);
};

const D = { id: 1, name: 'LordOS', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: true };
lord.screen.displays = [D]; lord.screen.width = 1920; lord.screen.height = 1080; globalThis.__lordScreen();
lord.wm = { grab: () => true, cancel: () => {}, pointer: () => ({ x: 0, y: 0, active: false, edges: 0 }), dragModifier: () => true };
sdk.settings.set({ welcomeShown: true });
// the scene's shim takes startShell: the SDK's own surfaces it would mount (LocaleRoot) are put here
rt.render(React.createElement(React.Fragment, null, React.createElement(() => globalThis.__shellElement), React.createElement(sdk.FloatingWindows), React.createElement(sdk.MaximizeMenu)));
await flush();

// the host tree under a window's frame, as sdk/handsmodel.js walks it
const under = (id) => {
  const out = [], top = sdk.wm.frameNode(id);
  const walk = (n, inside) => { if (!n) return; const now = inside || n.id === top; if (now && n.props) out.push(n); for (let c = n.first; c; c = c.next) walk(c, now); };
  for (const r of rt.hostRoots()) walk(r.node, false);
  return out;
};
const everything = () => { const out = []; const walk = (n) => { if (!n) return; if (n.props) out.push(n); for (let c = n.first; c; c = c.next) walk(c); }; for (const r of rt.hostRoots()) walk(r.node); return out; };
const st = (n) => n.props.style || {};
const NAMES = ['shell.classic.close', 'shell.classic.minimize', 'shell.classic.maximize', 'shell.classic.restore'];
const isButton = (n) => n.props.accessibilityRole === 'button' && typeof n.props.onClick === 'function' && typeof n.props.accessibilityLabel === 'string'
  && !/menuButton/.test(n.props.accessibilityLabel) && (n.props.style?.width || 0) > 0 && n.props.onMouseDown;
const buttons = (id) => under(id).filter(isButton);

// each theme's bar at the normal size, what its chrome adds over it, and its buttons' boxes at Small [w, h]
const M = { default: { bar: 40, over: 3, small: [18, 24], font: 13 }, classic: { bar: 34, over: 2, small: [37, 24], font: 12 },
  workspaces: { bar: 36, over: 2, small: [22, 22], font: 12.5 }, luna: { bar: 30, over: 3, small: [20, 24], font: 13 } }[theme];
const a = sdk.wm.open('calculator', { frame: { x: 200, y: 150, w: 700, h: 480 } });
await flush();
const barNode = (h) => under(a).find((n) => st(n).height === h && st(n).flexDirection === 'row' && typeof n.props.onDoubleClick === 'function');
const titleFont = () => under(a).filter((n) => typeof st(n).fontSize === 'number' && (st(n).whiteSpace === 'nowrap') && (st(n).fontWeight || st(n).flex)).map((n) => st(n).fontSize)[0];

// ---- the four sizes ----
check('the sizes, smallest first', sdk.WINDOW_BUTTON_SIZES, ['small', 'normal', 'large', 'xlarge']);
const DEF = { small: Math.min(M.bar, 24), normal: M.bar, large: Math.round(M.bar * 1.25), xlarge: Math.round(M.bar * 1.5) };
for (const size of sdk.WINDOW_BUTTON_SIZES) {
  sdk.settings.set({ windowButtonSize: size });
  await flush();
  check(`${size}: a title bar ${DEF[size]} px high`, !!barNode(DEF[size]), true);
  check(`${size}: the window manager knows the frame (chrome)`, sdk.windowChrome().h, DEF[size] + M.over);
  const b = buttons(a);
  check(`${size}: three named buttons`, b.length, 3);
  check(`${size}: every button's box fits in the bar`, b.every((n) => st(n).height <= DEF[size] && st(n).width > 0), true);
}
// (0.8.10) Flow: hovering the lights shows the green one's tiling glyph (a rounded square cut along its diagonal, top left
// to bottom right) instead of a +, at every size; the close and minimize glyphs are as they were
if (theme === 'default') {
  const desc = (n) => { const out = []; const walk = (c) => { for (; c; c = c.next) { if (c.props) out.push(c); walk(c.first); } }; walk(n?.first); return out; };
  const group = () => under(a).find((n) => typeof n.props.onMouseEnter === 'function' && st(n).flexDirection === 'row' && desc(n).some(isButton));
  for (const size of sdk.WINDOW_BUTTON_SIZES) {
    sdk.settings.set({ windowButtonSize: size });
    await flush();
    const g = group();
    check(`${size}: no glyph before the pointer is on the lights`, desc(buttons(a)[2]).filter((n) => st(n).position === 'absolute' && st(n).backgroundColor).length, 0);
    g.props.onMouseEnter();
    await flush();
    const [close, minimize, maximize] = buttons(a);
    const shapes = (n) => desc(n).filter((c) => st(c).position === 'absolute' && st(c).backgroundColor);
    const side = sdk.scaledBar(7, size), gap = sdk.scaledBar(1.25, size);
    const sq = shapes(maximize).find((c) => st(c).width === side && st(c).height === side && st(c).borderRadius > 0 && !st(c).transform);
    const cut = shapes(maximize).find((c) => st(c).transform === 'rotate(45deg)' && st(c).height === gap);
    check(`${size}: the green light shows a square cut top left to bottom right`, [!!sq, !!cut, shapes(maximize).length], [true, true, 2]);
    check(`${size}: ...the cut in the light's own color, the square in the glyph color, both centered`,
      [st(cut).backgroundColor, st(sq).backgroundColor === sdk.solidOver('rgba(0,0,0,0.6)', '#28c840'), st(sq).left === st(sq).top, st(cut).left + st(cut).width / 2 === st(sq).left + side / 2],
      ['#28c840', true, true, true]);
    check(`${size}: ...and no + (no upright bar)`, shapes(maximize).some((c) => st(c).transform === 'rotate(90deg)'), false);
    check(`${size}: close keeps its x and minimize its bar`, [shapes(close).map((c) => st(c).transform), shapes(minimize).length], [['rotate(45deg)', 'rotate(-45deg)'], 1]);
    group().props.onMouseLeave();
    await flush();
  }
}
sdk.settings.set({ windowButtonSize: 'small' });
await flush();
check('Small: the buttons\' boxes (what takes the click)', buttons(a).map((n) => [st(n).width, st(n).height]), [M.small, M.small, M.small]);
check('Small: a comfortable target, at least 18 px wide and 22 px high', buttons(a).every((n) => st(n).width >= 18 && st(n).height >= 22), true);
check('Small: the title is one notch smaller', titleFont(), M.font - 1);
check('Small: the buttons keep their names', buttons(a).map((n) => n.props.accessibilityLabel).sort(), NAMES.slice(0, 3).sort());
sdk.settings.set({ windowButtonSize: 'normal' });
await flush();
check('Normal: the title at the theme\'s own size', titleFont(), M.font);
check('a value this LordOS doesn\'t know reads as Normal', sdk.windowButtonSizePref({ windowButtonSize: 'tiny' }), 'normal');

// ---- Title bar height (the stub's theme has no id: the style is '') ----
const height = async (px) => { sdk.settings.set(sdk.titleBarHeightPatch(sdk.settings.get(), '', px)); await flush(); };
check('the bar the theme\'s chrome declares', sdk.themeTitleBar(), M.bar);
for (const size of sdk.WINDOW_BUTTON_SIZES) {
  sdk.settings.set({ windowButtonSize: size });
  const r = sdk.titleBarRange(M.bar, size);
  for (const [what, px, want] of [['minimum', r.min, r.min], ['under the minimum', r.min - 7, r.min], ['maximum', r.max, r.max], ['over the maximum', r.max + 30, r.max], ['Default', null, r.def]]) {
    await height(px);
    check(`${size}, ${what}: the bar is ${want} px`, !!barNode(want), true);
    check(`${size}, ${what}: the chrome follows`, sdk.windowChrome().h, want + M.over);
    const b = buttons(a);
    check(`${size}, ${what}: three buttons, inside the bar`, [b.length, b.every((n) => st(n).height <= want)], [3, true]);
  }
}
sdk.settings.set({ windowButtonSize: 'normal' });
await height(20);
check('20 px at Normal', sdk.windowChrome().h, 20 + M.over);
sdk.settings.set({ windowButtonSize: 'xlarge' });
await flush();
check('...Extra large holds it to its own minimum (30 px), what is saved stays', [sdk.windowChrome().h, sdk.titleBarHeightPref(sdk.settings.get(), '')], [30 + M.over, 20]);
sdk.settings.set({ windowButtonSize: 'normal' });
await flush();
check('...and back at Normal it is 20 px again', sdk.windowChrome().h, 20 + M.over);
// a maximized window fills the work area with the new bar: its content is the frame less the chrome
await height(null);
check('Default again', sdk.windowChrome().h, M.bar + M.over);

// ---- the tiling menu on the maximize button ----
const maxButton = () => buttons(a).find((n) => n.props.accessibilityLabel === NAMES[2] || n.props.accessibilityLabel === NAMES[3]);
const sensor = () => { const b = maxButton(); for (let c = b?.first; c; c = c.next) if (c.props?.accessibilityRole === 'none') return c; return null; };
const ev = (type, n, button = 0) => globalThis.__lordEvent(type, n ? n.id : 0, 870, 160, button);
const click = (n, button = 0) => { ev('down', n, button); ev('up', n, button); };
const away = () => globalThis.__lordEvent('move', 0, 5, 900, 0);
const menu = () => sdk.maximizeMenu.get();
const items = () => everything().filter((n) => n.props.accessibilityRole === 'menuitem' && typeof n.props.accessibilityLabel === 'string' && /^shell\.(window|ws)\./.test(n.props.accessibilityLabel));
const place = () => { const s = sensor(); if (s) layouts.set(s.id, [860, 155, 20, 20]); return s; };
let s = place();
check('the maximize button keeps its name, and what watches the pointer has none', [maxButton()?.props.accessibilityLabel, s?.props.accessibilityRole], [NAMES[2], 'none']);
const { serializeTree, makeRefs } = await import('../../sdk/handsmodel.js');
const tree = serializeTree(rt.hostRoots(), { box: () => [0, 0, 10, 10], refs: makeRefs(), filter: 'interactive' }).text;
const maxLines = tree.split('\n').filter((l) => l.includes('shell.classic.maximize'));
if (process.env.VERBOSE) console.log('ok tree ' + JSON.stringify(maxLines));
check('Hands reads Maximize once, as a button, with no bare clickable inside it', [maxLines.length, /^\s*button /.test(maxLines[0] || '')], [1, true]);

ev('move', s);
await wait(HOVER_MS - 200);
check('resting less than half a second: nothing opens', menu(), null);
await wait(300);
check('resting on the button opens the menu for that window', menu()?.id, a);
check('...without taking the keyboard (the person may be typing)', menu()?.keys, false);
const labels = items().map((n) => n.props.accessibilityLabel);
const ZONES = ['left', 'right', 'top', 'bottom', 'top-left', 'top-right', 'bottom-left', 'bottom-right', 'left-third', 'center-third', 'right-third', 'left-two-thirds', 'right-two-thirds'];
check('...Move & Resize: the halves, the corners and the thirds, each with a name', ZONES.every((z) => labels.includes(`shell.window.zone.${z}`)), true);
check('...Fill & Arrange: Fill and the five arrangements', ['shell.window.fill', 'shell.window.arrange.leftRight', 'shell.window.arrange.rightLeft', 'shell.window.arrange.topBottom', 'shell.window.arrange.bottomTop', 'shell.window.arrange.quarters'].every((k) => labels.includes(k)), true);
check('...Full Screen for a LordOS app, and no Previous Size while it is neither maximized nor snapped', [labels.includes('shell.window.fullScreen'), labels.includes('shell.window.previousSize')], [true, false]);
check('...the arrangements wait for a second window (disabled)', items().filter((n) => /arrange/.test(n.props.accessibilityLabel)).every((n) => n.props.accessibilityState?.disabled === true), true);
if (theme === 'workspaces') check('...Workspaces adds its own layouts row', labels.includes('shell.ws.snapfly.open'), true);
// a plain click with the menu open: exactly the theme's own click
click(s);
await flush();
check('a click on the button with the menu open: maximized as always, and the menu closed', [!!sdk.wm.get(a).maximized, menu()], [true, null]);
s = place();
away();
ev('move', s);
await wait(HOVER_MS + 100);
check('maximized: the menu offers Return to Previous Size', items().some((n) => n.props.accessibilityLabel === 'shell.window.previousSize'), true);
click(items().find((n) => n.props.accessibilityLabel === 'shell.window.previousSize'));
await flush();
check('...which puts the window back, and closes the menu', [!!sdk.wm.get(a).maximized, sdk.wm.get(a).w, menu()], [false, 700, null]);
s = place();
away();
ev('move', s);
click(s);
await wait(HOVER_MS + 100);
check('a click before the half second: maximized, and no menu after it', [!!sdk.wm.get(a).maximized, menu()], [true, null]);
sdk.wm.toggleMaximize(a);
await flush();
s = place();
away();
ev('move', s);
await wait(HOVER_MS + 100);
click(items().find((n) => n.props.accessibilityLabel === 'shell.window.zone.left'));
await flush();
check('Left: the window takes the left half (wm.snap, as from the Window menu)', [sdk.wm.get(a).snapped, menu()], ['left', null]);
sdk.wm.snap(a, 'restore');
await flush();
// leaving the button and the panel closes it
s = place();
away();
ev('move', s);
await wait(HOVER_MS + 100);
const panel = everything().find((n) => n.props.accessibilityRole === 'menu' && n.props.accessibilityLabel === 'shell.window.tiling');
ev('move', panel);
await wait(LEAVE_MS + 150);
check('the pointer on the panel: it stays', menu()?.id, a);
away();
await wait(LEAVE_MS + 150);
check('the pointer away from the button and the panel: it closes', menu(), null);
// Escape
ev('move', s);
await wait(HOVER_MS + 100);
globalThis.__lordKey(1, 1);
await flush();
check('Escape closes it', menu(), null);
away();
// a press elsewhere
ev('move', s);
await wait(HOVER_MS + 100);
globalThis.__lordEvent('down', sdk.wm.frameNode(a), 500, 400, 0);
globalThis.__lordEvent('up', sdk.wm.frameNode(a), 500, 400, 0);
await flush();
check('a press outside closes it', menu(), null);
away();
// never while a window is dragged, or a button is held
sdk.moveGrab.set({ id: a, edges: 0 });
ev('move', s);
await wait(HOVER_MS + 100);
check('a window being moved: resting on the button opens nothing', menu(), null);
sdk.moveGrab.set(null);
away();
globalThis.__lordEvent('down', sdk.wm.frameNode(a), 500, 400, 0);
ev('move', s);
await wait(HOVER_MS + 100);
check('a mouse button held (a drag passing over): nothing opens', menu(), null);
globalThis.__lordEvent('up', sdk.wm.frameNode(a), 500, 400, 0);
await flush();
away();
// a right click, and a long press
s = place();
click(s, 2);
await flush();
check('a right click opens it at once, with the keyboard', [menu()?.id, menu()?.keys, !!sdk.wm.get(a).windowMenu], [a, true, false]);
sdk.closeMaximizeMenu();
await flush();
ev('down', s);
await wait(PRESS_MS + 100);
check('a long press opens it', menu()?.id, a);
ev('up', s);
await flush();
check('...and its release is not a click: the window is not maximized, the menu stays', [!!sdk.wm.get(a).maximized, menu()?.id], [false, a]);
sdk.closeMaximizeMenu();
await flush();
// a second window: the arrangements work
const b2 = sdk.wm.open('files', { frame: { x: 900, y: 300, w: 500, h: 300 } });
sdk.wm.focus(a);
await flush();
s = place();
click(s, 2);
await flush();
const lr = items().find((n) => n.props.accessibilityLabel === 'shell.window.arrange.leftRight');
check('with a second window Left & Right can be chosen', lr?.props.accessibilityState?.disabled, false);
click(lr);
await flush();
check('...and arranges the two (wm.arrange)', [sdk.wm.get(a).snapped, sdk.wm.get(b2).snapped], ['left', 'right']);
sdk.wm.snap(a, 'restore'); sdk.wm.snap(b2, 'restore');
await flush();
// Full Screen, and the way back
s = place();
click(s, 2);
await flush();
click(items().find((n) => n.props.accessibilityLabel === 'shell.window.fullScreen'));
await flush();
check('Full Screen: the window is full screen, marked as the shell\'s', [!!sdk.wm.get(a).fullscreen, !!sdk.wm.get(a).shellFull], [true, true]);
const strip = everything().find((n) => st(n).height === 3 && st(n).top === 0 && typeof n.props.onMouseEnter === 'function');
globalThis.__lordEvent('move', strip.id, 900, 1, 0);
await flush();
const exit = everything().find((n) => n.props.accessibilityLabel === 'shell.window.exitFullScreen');
check('...the top edge shows Exit Full Screen', !!exit, true);
click(exit);
await flush();
check('...which goes back to the window', [!!sdk.wm.get(a).fullscreen, !!sdk.wm.get(a).shellFull], [false, false]);
// the switch
sdk.settings.set({ windowMaximizeMenu: false });
await flush();
check('the switch off: nothing watches the button', sensor(), null);
check('...and the button is still there, named', maxButton()?.props.accessibilityLabel, NAMES[2]);
click(maxButton());
await flush();
check('...its click still maximizes', !!sdk.wm.get(a).maximized, true);
process.exit(0);
