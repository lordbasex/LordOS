// hands_names_scene.mjs — the shell's glyph-only buttons have accessible names (ws170 QA BUG-11: Hands' find "Trash" didn't
// find the Dock's Trash), run by tests/workspaces_test.mjs: node tests/workspaces_test.mjs hands_names_scene.mjs
// <default|workspaces>. Over the theme's real host tree (runtime hostRoots, first/next, as sdk/handsmodel.js walks it):
// Flow's Dock (every app icon and the Trash) and its menu bar's glyph items, Workspaces' column (the spine) and its bar
// buttons each carry an accessibilityLabel (their role stays "clickable", which Hands' e2e finds them by). The stub has no catalogs: a label is its locale key.
// Prints "ok <name>" or "FAIL <name> <detail>".
const React = (await import('react')).default;
const rt = await import('@lordos/runtime');
const sdk = await import('@lordos/sdk');
const theme = globalThis.__themeUnderTest;
if (theme === 'default') await import('../../themes/default/index.jsx');
else await import('../../themes/workspaces/index.jsx');
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 5)); for (let i = 0; i < 10; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const D = { id: 1, name: 'LordOS', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: true };
lord.screen.displays = [D]; lord.screen.width = 1920; lord.screen.height = 1080; globalThis.__lordScreen();
sdk.settings.set({ welcomeShown: true });
rt.render(React.createElement(() => globalThis.__shellElement));
await flush();

const all = [];
const walk = (n, d) => { if (!n || d > 200) return; if (n.props) all.push(n); for (let c = n.first; c; c = c.next) walk(c, d + 1); };
for (const r of rt.hostRoots()) walk(r.node, 0);
const labelled = (pred) => all.filter((n) => pred(n.props));
const named = (n) => typeof n.props.accessibilityLabel === 'string' && n.props.accessibilityLabel.length > 0;
if (theme === 'default') {
  const trash = labelled((p) => p.dropTrash);
  check('Flow: the Dock\'s Trash is named Trash', trash.length === 1 && named(trash[0]) && trash[0].props.accessibilityLabel === 'shell.trash.name',
    JSON.stringify(trash.map((n) => n.props.accessibilityLabel)));
  const names = labelled((p) => p.accessibilityLabel === 'shell.shortcuts.search' || p.accessibilityLabel === 'shell.shortcuts.quickSettings' || p.accessibilityLabel === 'LordOS');
  check('Flow: the menu bar\'s logo, search and quick settings are named', names.length >= 3 && names.every(named), String(names.length));
  const dockIcons = all.filter((n) => typeof n.props.onContextMenu === 'function' && typeof n.props.onMouseDown === 'function' && n.props.style?.position === 'absolute' && !n.props.dropTrash);
  check('Flow: every Dock icon is named', dockIcons.length > 0 && dockIcons.every(named), JSON.stringify(dockIcons.map((n) => n.props.accessibilityLabel)));
  // QA ws224 (F6): nothing an agent can press in the menu bar reads as a bare "clickable": Cleaner's item by the clock
  // (and an app's own item, a Linux app's tray icon) had an icon and no name
  const { serializeTree, makeRefs } = await import('../../sdk/handsmodel.js');
  // the stub starts no shell service: Cleaner's item is registered as startShell does
  (await import('../../sdk/cleanerstatus.jsx')).startCleanerStatus();
  await flush();
  all.length = 0;
  for (const r of rt.hostRoots()) walk(r.node, 0);
  const bar = rt.hostRoots();
  const lines = serializeTree(bar, { box: () => [0, 0, 10, 10], refs: makeRefs(), filter: 'interactive' }).text.split('\n');
  const bare = lines.filter((l) => /^\s*(clickable|button) \[ref_\d+\]/.test(l));
  check('Flow: every item of the menu bar and the Dock has a name', lines.length >= 4 && bare.length === 0, JSON.stringify(bare));
  const cleanerItem = labelled((p) => p.accessibilityLabel === 'apps.cleaner' && p.accessibilityRole === 'button');
  check('Flow: Cleaner\'s item by the clock is a button named Cleaner', cleanerItem.length >= 1, String(cleanerItem.length));
  // a Stepper with a label: the control and its two buttons say what the number is
  {
    rt.render(React.createElement(sdk.View, null, globalThis.__shellElement, React.createElement(sdk.Stepper, { value: 5, onChange: () => {}, format: (v) => String(v).padStart(2, '0'), label: 'hours' }),
      React.createElement(sdk.Stepper, { value: 1, onChange: () => {} })));
    await flush();
    const now = [];
    const walk2 = (n, d) => { if (!n || d > 200) return; if (n.props) now.push(n); for (let c = n.first; c; c = c.next) walk2(c, d + 1); };
    for (const r of rt.hostRoots()) walk2(r.node, 0);
    const lab = now.map((n) => n.props.accessibilityLabel).filter((x) => typeof x === 'string' && x.startsWith('hours'));
    check('a Stepper with a label names itself and its buttons', ['hours 05', 'hours −', 'hours +'].every((x) => lab.includes(x)), JSON.stringify(lab));
  }
} else {
  const spine = labelled((p) => typeof p.accessibilityLabel === 'string' && p.accessibilityLabel.startsWith('shell.ws.spine.'));
  check('Workspaces: the column\'s buttons are named', spine.length >= 8 && spine.every(named), String(spine.length));
}
process.exit(0);
