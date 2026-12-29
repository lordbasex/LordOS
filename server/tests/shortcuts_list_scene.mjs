// shortcuts_list_scene.mjs — Settings → Keyboard's list of shortcuts (sdk/shortcuts.js shortcutList) over a whole theme,
// run by tests/workspaces_test.mjs: node tests/workspaces_test.mjs shortcuts_list_scene.mjs <default|classic>. A modifier
// shown by itself (❖ pressed alone for Flow's Apps, ⌥ alone for the menu bar) is labelled "<key> alone"
// (shell.shortcuts.alone), never a bare "❖" next to the other key, which read as ❖+F4 (ws170 QA BUG-21).
// Prints "ok <name>" or "FAIL <name> <detail>".
const React = (await import('react')).default;
const rt = await import('@lordos/runtime');
const sdk = await import('@lordos/sdk');
const theme = globalThis.__themeUnderTest;
if (theme === 'default') await import('../../themes/default/index.jsx');
else if (theme === 'classic') await import('../../themes/classic/index.jsx');
else await import('../../themes/workspaces/index.jsx');
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 5)); };
const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${name}` : `FAIL ${name} got ${g}, want ${w}`);
};
const D = { id: 1, name: 'LordOS', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: true };
lord.screen.displays = [D]; lord.screen.width = 1920; lord.screen.height = 1080; globalThis.__lordScreen();
sdk.settings.set({ welcomeShown: true });
rt.render(React.createElement(() => globalThis.__shellElement));
await flush();
const rows = sdk.shortcutList().flatMap((g) => g.items);
const lone = new Set(['❖', '⌥', '⌃', '⇧']);
check(`${theme}: no row shows a bare modifier`, rows.filter((r) => r.combos.some((c) => lone.has(c))).map((r) => r.id), []);
const alone = sdk.t('shell.shortcuts.alone', { key: '❖' });
if (theme === 'default') check('default: Apps is "❖ alone" and F4', rows.find((r) => r.id === 'launcher')?.combos, [alone, 'F4']);
if (theme === 'classic') check('classic: the Start menu is "❖ alone"', rows.find((r) => r.id === 'start')?.combos, [alone]);
// the Keyboard page's hints name the layout switch in words from BASE, never "❖⌥Space", read as Alt+Space (#348)
const space = sdk.t('shell.shortcuts.space');
check(`${theme}: the layout switch in words`, sdk.shortcutWords('nextKeyboard'), [`Super+Alt+${space}`, `Ctrl+Alt+${space}`]);
check(`${theme}: every key in words`, sdk.comboWords('Meta+Shift+Escape'), 'Super+Shift+Esc');
// and every language's hints take both from there ({a} and {b}), with no ⌥ or ❖ left in them
const fs = await import('node:fs');
const dir = `${process.cwd()}/../assets/locales/`;   // run from server/ (the scene is bundled into /tmp)
const bad = fs.readdirSync(dir).filter((l) => {
  const s = JSON.parse(fs.readFileSync(`${dir}${l}/settings.json`, 'utf8'));
  return ['ime.hint', 'kb.hintSeveral'].some((k) => !s[k]?.includes('{a}') || !s[k].includes('{b}') || /[⌥❖]/.test(s[k]));
});
check(`${theme}: the hints name both keys in every language`, bad, []);
// 半角/全角 on a Japanese keyboard, alone: the next input source with two or more, nothing with one (#675)
const zenkaku = async (mods) => { globalThis.__lordKey(85, 1, '', '', '', mods); globalThis.__lordKey(85, 0, '', '', '', mods); await flush(); return sdk.settings.get().keyboardIndex || 0; };
(await import('../../sdk/shortcuts.js')).resetShortcuts();   // the dispatcher startShell installs (the harness catches startShell)
sdk.settings.set({ keyboards: [{ layout: 'jp', variant: '' }, { layout: 'us', variant: '', ime: 'kana' }], keyboardIndex: 0 });
check(`${theme}: 半角/全角 switches the input source, and back`, [await zenkaku(0), await zenkaku(0)], [1, 0]);
check(`${theme}: ⇧半角/全角 doesn't`, await zenkaku(1), 0);
sdk.settings.set({ keyboards: [{ layout: 'jp', variant: '' }], keyboardIndex: 0 });
check(`${theme}: with one source nothing happens`, await zenkaku(0), 0);
process.exit(0);
