// bars_own_display_scene.mjs — a Dock, a menu bar or a taskbar that hides never shows on the monitor beside its own, in
// every official theme, run by tests/workspaces_test.mjs:
// node tests/workspaces_test.mjs bars_own_display_scene.mjs <default|classic|luna|cube|workspaces>.
// Reported with two monitors side by side, Flow's Dock on the left edge of the right one and set never to hide: with a
// window full screen there, the whole Dock was drawn on the right edge of the other monitor, just past its own edge.
// The theme's real tree over a stub `lord`, with a second monitor (another size and another scale, not lined up) past
// each edge a bar can be at, and each way of hiding. In every frame, also those of the slide, nothing that the bars'
// layers draw may fall on the other monitor once clipped by its ancestors; under a full-screen window nothing of the bar
// is drawn at all; it comes back when the pointer rests on its own edge (never on the other monitor's side of it), goes
// when the pointer leaves, and is back after leaving full screen. In Flow also a drag onto the Dock while it is hidden.
// The slide runs on a clock of its own, one step per frame, so a busy computer can't skip the frames that matter.
// Prints one line per check: "ok <name>" or "FAIL <name> …".
let clock = 1000;
Object.defineProperty(globalThis.performance, 'now', { value: () => clock, configurable: true });
let rafs = new Map(), rafId = 0;
globalThis.requestAnimationFrame = (fn) => { rafs.set(++rafId, fn); return rafId; };
globalThis.cancelAnimationFrame = (id) => { rafs.delete(id); };

const React = (await import('react')).default;
const rt = await import('@lordos/runtime');
const sdk = await import('@lordos/sdk');
const { apps } = await import('@lordos/apps');
(await import('../../sdk/layers.js')).enableShellLayers();      // as startShell does: the bars in their own layers
const theme = globalThis.__themeUnderTest;
if (theme === 'default') await import('../../themes/default/index.jsx');
else if (theme === 'classic') await import('../../themes/classic/index.jsx');
else if (theme === 'luna') await import('../../themes/luna/index.jsx');
else if (theme === 'cube') await import('../../themes/cube/index.jsx');
else await import('../../themes/workspaces/index.jsx');

const { styles, texts, parents, removed, props, kids } = globalThis.__lordTest;
const flush = async () => { for (let i = 0; i < 12; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

// ---- what a layer draws, as lord-server would: boxes from the styles, clipped by the ancestors that hide what overflows
const num = (v, of) => (typeof v === 'number' ? v : typeof v === 'string' && v.endsWith('%') ? (parseFloat(v) / 100) * of : undefined);
const cut = (a, b) => { const x0 = Math.max(a.x0, b.x0), y0 = Math.max(a.y0, b.y0), x1 = Math.min(a.x1, b.x1), y1 = Math.min(a.y1, b.y1); return x1 > x0 && y1 > y0 ? { x0, y0, x1, y1 } : null; };
const paints = (id, s) => texts.has(id) || !!props.get(id)?.src || ['backgroundColor', 'gradient', 'borderWidth', 'shadowColor', 'backdropBlur'].some((k) => !!s[k]);
function drawn(layers) {
  const out = [];
  const walk = (id, box, clip) => {
    const s = styles.get(id);
    if (removed.has(id) || !s || s.display === 'none') return;
    const W = box.x1 - box.x0, H = box.y1 - box.y0;
    const l = num(s.left, W), r = num(s.right, W), t = num(s.top, H), b = num(s.bottom, H);
    // (a size the engine would measure, or one a row gives: the parent's, as far as it goes)
    const w = num(s.width, W) ?? (l != null && r != null ? W - l - r : l != null || r != null ? 20 : W);
    const h = num(s.height, H) ?? (t != null && b != null ? H - t - b : t != null || b != null ? 20 : H);
    let x0 = l != null ? box.x0 + l : r != null ? box.x1 - r - w : box.x0, y0 = t != null ? box.y0 + t : b != null ? box.y1 - b - h : box.y0;
    x0 += s.translateX || 0; y0 += s.translateY || 0;
    const own = { x0, y0, x1: x0 + w, y1: y0 + h };
    if (paints(id, s)) { const seen = cut(own, clip); if (seen) out.push({ id, ...seen }); }
    const inner = s.overflow === 'hidden' ? cut(own, clip) : clip;
    if (inner) for (const k of kids.get(id) || []) walk(k, own, inner);
  };
  const screen = { x0: -1e5, y0: -1e5, x1: 1e5, y1: 1e5 };
  for (const [id, s] of styles) {
    if (layers.includes(s.zIndex) && s.pointerEvents === 'box-none' && s.width === lord.screen.width && !removed.has(id)) walk(id, { x0: 0, y0: 0, x1: s.width, y1: s.height }, screen);
  }
  return out;
}
const DOCK = sdk.LAYERS?.dock ?? 10, MENUBAR = sdk.LAYERS?.menubar ?? 20, TOOLTIP = sdk.LAYERS?.tooltip ?? 80;
const boxOf = (d) => ({ x0: d.x, y0: d.y, x1: d.x + d.w, y1: d.y + d.h });

let M = null, N = null, layer = DOCK;
let spill = '', sizes = new Set();
// how much of the bar is in view on its own display
const inView = () => drawn([layer]).reduce((a, k) => { const v = cut(k, boxOf(M)); return a + (v ? (v.x1 - v.x0) * (v.y1 - v.y0) : 0); }, 0);
function probe() {
  const bad = drawn([DOCK, MENUBAR, TOOLTIP]).map((k) => cut(k, boxOf(N))).filter(Boolean);
  if (bad.length && !spill) { const k = bad[0]; spill = `${bad.length} boxes, the first at ${[k.x0, k.y0, k.x1, k.y1].map(Math.round)}`; }
  sizes.add(Math.round(inView()));
}
// frames, until `done` says so (and a few more): each one is looked at
async function frames(done, max = 4000) {
  const end = Date.now() + max;
  let extra = 3;
  while (Date.now() < end) {
    clock += 16;
    const now = rafs; rafs = new Map();
    for (const fn of now.values()) fn(clock);
    await flush();
    probe();
    if (!rafs.size && done() && --extra < 0) return true;
    await new Promise((res) => setTimeout(res, 4));
  }
  return false;
}
const during = async (ms) => { const end = Date.now() + ms; await frames(() => Date.now() >= end, ms + 4000); };
const pointer = async (x, y, id = 0) => { globalThis.__lordEvent('move', id, x, y, 0); await flush(); };
const part = (name, ok) => { check(name, ok && !spill, `${ok ? '' : `in view ${Math.round(inView())}`} ${spill ? `on the other monitor: ${spill}` : ''}`); spill = ''; sizes = new Set(); };

async function plug(edge) {
  const m = { id: 1, name: 'DP-1', w: 1920, h: 1080, scale: 100, main: true }, n = { id: 2, name: 'DP-2', w: 2560, h: 1440, scale: 125, main: false };
  if (edge === 'left') { Object.assign(n, { x: 0, y: 0 }); Object.assign(m, { x: 2560, y: 200 }); }
  else if (edge === 'right') { Object.assign(m, { x: 0, y: 200 }); Object.assign(n, { x: 1920, y: 0 }); }
  else if (edge === 'top') { Object.assign(n, { x: 0, y: 0 }); Object.assign(m, { x: 300, y: 1440 }); }
  else { Object.assign(m, { x: 300, y: 0 }); Object.assign(n, { x: 0, y: 1080 }); }
  M = m; N = n;
  lord.screen.displays = [m, n];
  lord.screen.width = Math.max(m.x + m.w, n.x + n.w);
  lord.screen.height = Math.max(m.y + m.h, n.y + n.h);
  globalThis.__lordScreen();
  await flush();
}
const mid = () => [M.x + M.w / 2, M.y + M.h / 2];
const at = (edge, out = 0) => (edge === 'left' ? [M.x - out, M.y + M.h / 2] : edge === 'right' ? [M.x + M.w - 1 + out, M.y + M.h / 2]
  : edge === 'top' ? [M.x + M.w / 2, M.y - out] : [M.x + M.w / 2, M.y + M.h - 1 + out]);

sdk.configureWindows({ apps, fullscreenDesktops: true });
sdk.settings.set({ welcomeShown: true, menuBarAllDisplays: false });
await plug('left');
function Shell() {
  const [rev, set] = React.useState(0);
  React.useEffect(() => rt.onScreenChange(() => set((v) => v + 1)), []);
  return React.cloneElement(globalThis.__shellElement, { screenRev: rev });
}
rt.render(React.createElement(Shell));
await flush();
const W = 'calculator';
const win = (x) => sdk.windows.set([{ id: W, app: W, desktop: sdk.activeDesktop.get(), x: M.x + 500, y: M.y + 300, w: 700, h: 400, maximized: false, snapped: null, ...x }]);

// one bar at one edge, with a monitor past that edge, through a full-screen window and back
async function cycle(name, edge, z, patch, { rest = true } = {}) {
  layer = z;
  sdk.settings.set(patch);
  await plug(edge);
  win();
  await pointer(...mid());
  await frames(() => (inView() > 0) === rest);
  part(`${name}: at rest ${rest ? 'in view on its own display' : 'hidden'}`, (inView() > 0) === rest);
  sdk.wm.toggleFullScreen(W);
  await flush();
  check(`${name}: full screen covers its display`, sdk.fullscreenBarIds().join() === '1', sdk.fullscreenBarIds().join());
  await frames(() => inView() === 0);
  part(`${name}: under a full-screen window nothing of it is drawn, on either monitor`, inView() === 0);
  // on the other side of the edge the pointer brings nothing
  await pointer(...at(edge, 1));
  await during(260);
  part(`${name}: the other monitor's side of the edge brings nothing`, inView() === 0);
  await pointer(...at(edge));
  await frames(() => inView() > 0);
  const slid = sizes.size;
  part(`${name}: the pointer resting on its edge brings it back`, inView() > 0);
  check(`${name}: the slide was looked at frame by frame`, slid > 5, String(slid));
  await pointer(...mid());
  await frames(() => inView() === 0);
  part(`${name}: it goes when the pointer leaves`, inView() === 0);
  sdk.wm.toggleFullScreen(W);
  await flush();
  await frames(() => (inView() > 0) === rest);
  part(`${name}: after leaving full screen, as before`, (inView() > 0) === rest);
}

if (theme === 'default') {
  const hide = { never: { dockAutohide: false, dockIntellihide: false }, overlap: { dockAutohide: true, dockIntellihide: true }, always: { dockAutohide: true, dockIntellihide: false } };
  for (const edge of ['left', 'right', 'bottom']) for (const mode of Object.keys(hide)) {
    await cycle(`Dock ${edge}, ${mode}`, edge, DOCK, { dockPosition: edge, ...hide[mode] }, { rest: mode !== 'always' });
  }
  await cycle('menu bar', 'top', MENUBAR, { dockPosition: 'bottom', ...hide.never });
  // the bar hidden over a maximized window slides too
  sdk.settings.set(sdk.barHidePatch(sdk.settings.get(), 'maximized'));
  win({ maximized: true });
  await frames(() => inView() === 0);
  part('menu bar over a maximized window: hidden', inView() === 0);
  await pointer(...at('top'));
  await frames(() => inView() > 0);
  part('menu bar over a maximized window: back at its edge', inView() > 0);
  await pointer(...mid());
  await frames(() => inView() === 0);
  part('menu bar over a maximized window: it goes again', inView() === 0);
  sdk.settings.set(sdk.barHidePatch(sdk.settings.get(), 'never'));

  // ---- the pointer on the Dock when it goes (a click on an app that is full screen in its own desktop) ----
  layer = DOCK;
  sdk.settings.set({ dockPosition: 'left', ...hide.never });
  await plug('left');
  win();
  await pointer(...mid());
  await frames(() => inView() > 0);
  // (the Trash's own item, which carries dropTrash: the parent of its picture)
  const trash = () => drawn([DOCK]).filter((k) => /trash-/.test(props.get(k.id)?.src || '')).map((k) => parents.get(k.id));
  check('Dock: its Trash is there', trash().length === 1, String(trash().length));
  await pointer(M.x + 40, M.y + M.h / 2, trash()[0]);
  await frames(() => true);
  spill = '';
  sdk.wm.toggleFullScreen(W);
  await flush();
  await frames(() => inView() === 0);
  part('with the pointer on the Dock, full screen hides it too', inView() === 0);
  await pointer(...mid());
  await pointer(...at('left'));
  await frames(() => inView() > 0);
  await pointer(...mid());
  await frames(() => inView() === 0);
  part('and it still goes when the pointer leaves', inView() === 0);

  // ---- drags while it is hidden ----
  // from Files: the button is down and the pointer rests on the edge; the Trash is there to drop on
  await pointer(...mid());
  globalThis.__lordEvent('down', 0, ...mid(), 0); await flush();
  check('hidden: no Trash is left out of sight', trash().length === 0, String(trash().length));
  await pointer(...at('left'));
  await frames(() => inView() > 0);
  part('a drag from Files to the edge brings the Dock', inView() > 0);
  check('and the Trash takes the drop', trash().length === 1, String(trash().length));
  globalThis.__lordEvent('up', trash()[0], M.x + 40, M.y + M.h / 2, 0); await flush();
  await pointer(...mid());
  await frames(() => inView() === 0);
  part('after the drop it goes', inView() === 0);
  // an app from the launcher: the Dock comes at once, and the drop pins it
  sdk.beginDockDrag({ id: 'extra7', Icon: () => null, x: mid()[0], y: mid()[1], source: 'launchpad' });
  await pointer(mid()[0] - 60, mid()[1]);
  await frames(() => inView() > 0);
  part('an app dragged from the launcher brings the Dock', inView() > 0);
  await pointer(M.x + 40, M.y + M.h / 2);
  await frames(() => true);
  globalThis.__lordEvent('up', 0, M.x + 40, M.y + M.h / 2, 0); await flush();
  part('and nothing of it goes to the other monitor', true);
  check('the drop pins it', sdk.dock.isPinned('extra7'), JSON.stringify(sdk.dock.pinned()));
} else if (theme === 'classic') {
  for (const edge of ['bottom', 'top', 'left', 'right']) await cycle(`taskbar ${edge}`, edge, DOCK, { taskbarPosition: edge });
} else if (theme === 'luna') {
  await cycle('taskbar', 'bottom', DOCK, {});
} else if (theme === 'cube') {
  await cycle('reef', 'bottom', DOCK, {});
  await cycle('tide bar', 'top', MENUBAR, {});
} else {
  // Workspaces keeps full screen in place, above its bars, which never slide: they stay on their own display
  sdk.configureWindows({ apps, fullscreenDesktops: false });
  for (const edge of ['left', 'right', 'top', 'bottom']) {
    await plug(edge);
    win();
    await pointer(...mid());
    await during(60);
    part(`bars with a monitor at the ${edge}`, inView() > 0);
    sdk.wm.toggleFullScreen(W);
    await during(300);
    part(`bars with a monitor at the ${edge}, full screen`, true);
    sdk.wm.toggleFullScreen(W);
    await flush();
  }
}
process.exit(0);
