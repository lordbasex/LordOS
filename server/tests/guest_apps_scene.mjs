// guest_apps_scene.mjs — a Machines guest's apps mode (sdk/guestwin.js guestAppsMode) in every official theme, run by
// tests/workspaces_test.mjs: node tests/workspaces_test.mjs guest_apps_scene.mjs <default|classic|workspaces|cube|luna>.
// The host shows the guest's windows one by one, cut from its screen: while apps mode is on the theme draws nothing but
// its windows on black (no wallpaper, sky, desktop icons, widgets, Dock, taskbar, bar or spine), and when it goes off all
// of it comes back as it was. Read from the nodes the theme really makes, so a new bar or backdrop that forgets apps mode
// fails here whatever it is called. With a picture as the wallpaper and with none, on two displays. Luna ignored apps
// mode until 0.8.10.3. Prints "ok <name>" or "FAIL <name> <detail>".
globalThis.requestAnimationFrame ??= (fn) => setTimeout(() => fn(Date.now()), 16);
globalThis.cancelAnimationFrame ??= (id) => clearTimeout(id);
const React = (await import('react')).default;
const rt = await import('@lordos/runtime');
const sdk = await import('@lordos/sdk');
const theme = globalThis.__themeUnderTest;
if (theme === 'default') await import('../../themes/default/index.jsx');
else if (theme === 'classic') await import('../../themes/classic/index.jsx');
else if (theme === 'cube') await import('../../themes/cube/index.jsx');
else if (theme === 'luna') await import('../../themes/luna/index.jsx');
else await import('../../themes/workspaces/index.jsx');
const { styles, texts, parents, removed, props } = globalThis.__lordTest;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 5)); };
const settle = async () => { for (let i = 0; i < 4; i++) await flush(); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const D = { id: 1, name: 'LordOS', connector: 'LORD-1', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: true };
const E = { ...D, id: 2, connector: 'LORD-2', x: 1920, main: false };
lord.screen.displays = [D, E]; lord.screen.width = 3840; lord.screen.height = 1080; globalThis.__lordScreen();
sdk.settings.set({ welcomeShown: true });
rt.render(React.createElement(() => globalThis.__shellElement));
await settle();
const win = sdk.wm.open('calculator', { frame: { x: 300, y: 200, w: 600, h: 400 } });
await settle();

// the nodes from the root down to this one, or null when it isn't in the tree, isn't shown or belongs to a window
const chain = (id) => {
  const up = [];
  for (let n = id; n; n = parents.get(n)) {
    if (removed.has(n) || styles.get(n)?.display === 'none' || n === sdk.wm.frameNode(win)) return null;
    up.unshift(n);
  }
  return up;
};
// colours reach the engine as 0xAARRGGBB
const seen = (c) => (typeof c === 'number' ? (c >>> 24) !== 0 : !!c && c !== 'transparent');
const shows = (id) => { const s = styles.get(id) || {}, p = props.get(id) || {};
  return !!(p.src || texts.get(id) || seen(s.backgroundColor) || s.background || s.backgroundImage || s.border || s.boxShadow); };
// the screen's own box, the shell's outermost node: its background is not one of the things that go
const screenNode = () => { for (const [id, s] of styles) if (s.width === '100%' && s.height === '100%' && chain(id)?.length === top) return id; return 0; };
const top = Math.min(...[...styles].filter(([id, s]) => s.width === '100%' && s.height === '100%' && chain(id)).map(([id]) => chain(id).length));
// what is painted outside the windows
const drawn = () => {
  const out = [], root = screenNode();
  for (const id of new Set([...styles.keys(), ...texts.keys()])) {
    if (id === root || !shows(id) || !chain(id)) continue;
    const s = styles.get(id) || {}, p = props.get(id) || {};
    out.push(String(p.src || texts.get(id) || s.background || s.backgroundImage || s.backgroundColor || 'box'));
  }
  return out;
};
const windowShown = () => { const n = sdk.wm.frameNode(win); for (let p = n; p; p = parents.get(p)) if (removed.has(p) || styles.get(p)?.display === 'none') return false; return !!n; };
// something the size of a display behind the windows: a picture, a sky, a cube
const backdrops = () => [...styles].filter(([id, s]) => id !== screenNode() && s.width === D.w && s.height === D.h && s.left != null && chain(id)
  && [id, ...[...parents.keys()].filter((c) => chain(c)?.includes(id))].some(shows)).length;
const sorted = (l) => JSON.stringify([...l].sort());

for (const [what, wallpaper] of [['no picture chosen', null], ['a picture', 'aurora']]) {
  sdk.settings.set({ wallpaper });
  await settle();
  const before = drawn();
  check(`${theme}, ${what}: a desktop and its bars before`, backdrops() >= 2 && before.some((x) => /\d\d?:\d\d/.test(x)), sorted(before).slice(0, 300));
  sdk.guestAppsMode.set(true);
  await settle();
  const on = drawn(), bg = styles.get(screenNode())?.backgroundColor;
  check(`${theme}, ${what}: apps mode draws nothing but the windows`, on.length === 0 && backdrops() === 0, `${on.length}: ${on.slice(0, 6).join(' | ')}`);
  check(`${theme}, ${what}: on black`, bg === 0xff000000 || bg === '#000', String(bg));
  check(`${theme}, ${what}: the window is still there`, windowShown());
  sdk.guestAppsMode.set(false);
  await settle();
  const after = drawn();
  // the clock may have gone on to the next minute (or day) in between: its digits don't count
  const still = (l) => sorted(l.map((x) => x.replace(/\d+/g, '0')));
  const gone = before.filter((x) => !after.includes(x)), extra = after.filter((x) => !before.includes(x));
  check(`${theme}, ${what}: all of it back when it goes off`, still(after) === still(before), `${before.length} before, ${after.length} after; gone: ${gone.join(' | ')}; new: ${extra.join(' | ')}`);
}
process.exit(0);
