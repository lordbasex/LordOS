// driver.js — goes after the theme bundle in tests/app_scene_headless.sh launcher_terminal_scene (0.8.9.6.4): Flow's
// app launcher leaves out terminal programs (Terminal=true entries such as fish, htop and mc; terminal emulators such as
// XTerm and Foot; sdk/launchergridmodel.js) unless Settings → Desktop & Dock → App launcher turns them on. It reads the
// machine's own .desktop files, so what it can check depends on what is installed: each name it looks for and doesn't
// find on the system is reported as "not installed", never as missing. Screenshots: the System chip and a search for
// "term" with the switch off and on, and the Settings page with the switch. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const shownText = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const press = async (id, b = 0) => { const r = box(id); const [x, y] = [r[0] + r[2] / 2, r[1] + r[3] / 2]; ev('move', id, x, y); ev('down', id, x, y, b); ev('up', id, x, y, b); await sleep(500); };
  const key = (code, k) => { globalThis.__lordKey(code, 1, k, '', '', 0); globalThis.__lordKey(code, 0, k, '', '', 0); };
  const type = async (s) => { for (const ch of s) { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); await sleep(20); } };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(700);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  // the installed terminal programs this machine has, by the names the launcher would show
  const all = () => (typeof lord.apps.linux === 'function' ? lord.apps.linux(sdk.locale.get().lang) : []);
  const linuxAll = all().map((a) => ({ ...a, desktopId: a.id, kind: 'linux' }));
  const terminalNames = linuxAll.filter((a) => sdk.isTerminalProgram(a)).map((a) => a.name);
  log(`terminal programs installed: ${terminalNames.join(', ') || 'none'}`);
  const terminalShown = () => terminalNames.filter((nm) => shownText(nm));
  const openLauncher = async () => { key(62, 'F4'); await sleep(900); };
  const closeLauncher = async () => { key(62, 'F4'); await sleep(600); };          // F4 again: it toggles
  const chip = async (cat) => { const c = shownText(sdk.t(`shell.category.${cat}`)); if (c) await press(c); return !!c; };
  (async () => {
    await sleep(3000);
    const terminalApp = sdk.appName(sdk.getApp('terminal'));
    step('off by default', sdk.settings.get().launcherTerminalApps !== true);
    await openLauncher();
    step('the launcher opens', !!shownText(sdk.t('shell.category.all')));
    step('off: LordOS Terminal shows', !!shownText(terminalApp) || !(await chip('System')) || !!shownText(terminalApp));
    step('off: no terminal program in the grid', terminalShown().length === 0, terminalShown().join(', '));
    await chip('System');
    step('off: none in the System chip', terminalShown().length === 0, terminalShown().join(', '));
    await shot('off-system');
    await closeLauncher();
    await openLauncher();
    await type('term');
    await sleep(500);
    step('off: the launcher search leaves them out', terminalShown().length === 0, terminalShown().join(', '));
    await shot('off-search-term');
    await closeLauncher();

    sdk.settings.set({ launcherTerminalApps: true });
    await sleep(500);
    await openLauncher();
    await chip('System');
    const on = terminalShown();
    step('on: they show in the System chip', !terminalNames.length || on.length > 0, on.join(', ') || 'not installed');
    await shot('on-system');
    await closeLauncher();
    await openLauncher();
    await type('term');
    await sleep(500);
    step('on: the launcher search finds them', !terminalNames.length || terminalShown().length > 0, terminalShown().join(', ') || 'not installed');
    await shot('on-search-term');
    await closeLauncher();

    sdk.settings.set({ launcherTerminalApps: false });
    sdk.wm.open('settings', { args: { section: 'dock' } });
    await sleep(2500);
    const row = shownText(sdk.t('settings.dock.launcherTerminal'));
    step('Settings shows the switch', !!row);
    // scrolled into view: the wheel over the page until the row is in its upper half
    if (row) for (let i = 0; i < 20 && box(row)[1] > 450; i++) { ev('wheel', row, box(row)[0] + 5, 400, -3); await sleep(60); }
    await shot('settings');
    log('done');
  })();
})();
