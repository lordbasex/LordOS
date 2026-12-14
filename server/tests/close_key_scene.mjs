// close_key_scene.mjs — Alt+F4 closes the window in front in every theme (QA 2026-12-14, K-1), run by
// tests/workspaces_test.mjs: node tests/workspaces_test.mjs close_key_scene.mjs <default|classic|workspaces|cube|luna>.
// The window menu's Close shows "Alt+F4" in every theme (sdk/windowmenu.js), but only Classic and Luna had the key: in
// Flow, the Cube and Workspaces it closed nothing. The keys go in as lord-server sends them (__lordKey) through the real
// dispatcher (sdk/shortcuts.js) and window manager over the whole theme. Prints "ok <name>" or "FAIL <name> <detail>".
const React = (await import('react')).default;
const rt = await import('@lordos/runtime');
const sdk = await import('@lordos/sdk');
const theme = globalThis.__themeUnderTest;
if (theme === 'default') await import('../../themes/default/index.jsx');
else if (theme === 'classic') await import('../../themes/classic/index.jsx');
else if (theme === 'cube') await import('../../themes/cube/index.jsx');
else if (theme === 'luna') await import('../../themes/luna/index.jsx');
else await import('../../themes/workspaces/index.jsx');
const { wm, windows } = sdk;
const { shortcutReserved, resetShortcuts } = await import('../../sdk/shortcuts.js');
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 5)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const D = { id: 1, name: 'LordOS', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: true };
lord.screen.displays = [D]; lord.screen.width = 1920; lord.screen.height = 1080; globalThis.__lordScreen();
sdk.settings.set({ welcomeShown: true });
resetShortcuts();      // startShell's part (the harness replaces it): the dispatcher sees every key; the theme's table comes at its mount
rt.render(React.createElement(() => globalThis.__shellElement));
await flush();

const SHIFT = 1, CTRL = 2, ALT = 4, SUPER = 16;      // lord-server's modifier flags (runtime/events.js)
const F4 = 62, F3 = 61, LEFT_ALT = 56;
// the person's keys: ⌥ down, the key, the key up, ⌥ up (a QMP send-key and a real keyboard send the same four)
const press = async (code, name, flags) => {
  if (flags & ALT) globalThis.__lordKey(LEFT_ALT, 1, 'Alt', '', '', flags & ~ALT);
  globalThis.__lordKey(code, 1, name, '', '', flags);
  globalThis.__lordKey(code, 0, name, '', '', flags);
  if (flags & ALT) globalThis.__lordKey(LEFT_ALT, 0, 'Alt', '', '', flags & ~ALT);
  await flush();
};
const ids = () => windows.get().map((w) => String(w.id));
const open = async (app) => { wm.open(app, { frame: { x: 200, y: 150, w: 600, h: 400 } }); await flush(); };
// a window is gone once it left the list or is on its way out (the theme's closing animation)
const gone = (id) => { const w = wm.get(id); return !w || !!w.closing; };

// the shortcut is one of the shell's in this theme, and Settings → Keyboard lists it
check(`${theme}: Alt+F4 is the shell's`, shortcutReserved('Alt+F4') === true);
const rows = sdk.shortcutList().flatMap((g) => g.items);
const row = rows.filter((r) => r.labelKey === 'shell.shortcuts.closeWindow');
check(`${theme}: Settings lists Close Window once, with ⌥F4`, row.length === 1 && row[0].combos.length === 1 && /F4/.test(row[0].combos[0]), JSON.stringify(row));

// with no window, the key is nobody's and closes nothing
await press(F4, 'F4', ALT);
check(`${theme}: with no window Alt+F4 does nothing`, ids().length === 0, ids().join(' '));

await open('calculator');
await open('files');
const front = String(wm.focused());
const other = ids().find((id) => id !== front);
check(`${theme}: two windows, Files in front`, ids().length === 2 && front.split('#')[0] === 'files' && !!other, `${ids().join(' ')} front ${front}`);
check(`${theme}: with a window in front the key is taken`, sdk.shortcutTaken('Alt+F4') === true);

// other modifiers and other keys are not it
await press(F4, 'F4', ALT | SHIFT);
await press(F4, 'F4', ALT | CTRL);
await press(F3, 'F3', ALT);
check(`${theme}: Alt+Shift+F4, Ctrl+Alt+F4 and Alt+F3 close nothing`, !gone(front) && !gone(other), ids().join(' '));

await press(F4, 'F4', ALT);
check(`${theme}: Alt+F4 closes the window in front`, gone(front), ids().join(' '));
check(`${theme}: and only that one`, !gone(other), ids().join(' '));
for (let i = 0; i < 40 && wm.get(front); i++) await new Promise((res) => setTimeout(res, 25));   // its closing animation
await flush();
if (String(wm.focused()) !== other) { wm.focus(other); await flush(); }
await press(F4, 'F4', ALT);
check(`${theme}: Alt+F4 again closes the next one`, gone(other), `${ids().join(' ')} focused ${wm.focused()}`);
// the window menu's Close shows this key (sdk/windowmenu.js): the hint and the key stay the same thing
const fs = await import('node:fs');
const src = fs.readFileSync(`${process.cwd()}/../sdk/windowmenu.js`, 'utf8');   // run from server/
const hints = [...src.matchAll(/t\((?:mac \? )?'shell\.(?:window|classic)\.close'[^\n]*?hint: '([^']+)'/g)].map((m) => m[1]);
check(`${theme}: the window menu's Close shows a key the shell has`, hints.length >= 2 && hints.every((h) => shortcutReserved(h)), JSON.stringify(hints));
process.exit(0);
