// driver.js — goes after the theme bundle in tests/app_scene_headless.sh desk_icons_switch_scene (#307): the on/off
// switch of Settings → Desktop & Dock → Desktop icons in the running theme. It reads the theme's default (theme.json
// "desktopIcons": on in Flow, Classic and Luna, off in Workspaces), opens Settings on Desktop & Dock, checks the
// section and its switch are there, then turns the icons off and on again with a click on the switch: each time the
// setting (per theme) and the desktop follow, and the Desktop folder's files are untouched. Run it with every official
// theme, in en, es and ar. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const shownText = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const press = async (id) => { const r = box(id); const [x, y] = [r[0] + r[2] / 2, r[1] + r[3] / 2]; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); await sleep(900); };
  const exists = (p) => { try { return !!lord.fs.stat(p); } catch (e) { return false; } };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(700);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  // the desktop shows the note's icon (no window shows that name: Settings shows only the folder's path)
  const iconShown = () => !!shownText('notes.txt');
  // the switch of a row: from the label up, the first ancestor (at most 5 levels) holding a switch-sized node (Toggle
  // small: 36×20) on the label's line; the one nearest the end edge
  const switchOf = (labelId) => {
    const lb = labelId && box(labelId);
    if (!lb) return null;
    const under = (id, root) => { for (let p = P.parent.get(id), i = 0; p && i < 12; p = P.parent.get(p), i++) if (p === root) return true; return false; };
    let row = labelId;
    for (let lvl = 0; lvl < 5; lvl++) {
      row = P.parent.get(row);
      if (!row) return null;
      let best = null;
      for (const id of P.parent.keys()) {
        const b = box(id);
        if (!b || b[2] < 26 || b[2] > 64 || b[3] < 14 || b[3] > 34 || !under(id, row)) continue;
        if (b[1] + b[3] < lb[1] - 20 || b[1] > lb[1] + lb[3] + 20) continue;
        const edge = sdk.direction() === 'rtl' ? -b[0] : b[0];
        if (!best || edge > best.edge) best = { id, edge };
      }
      if (best) return best.id;
    }
    return null;
  };
  (async () => {
    await sleep(3000);
    const home = lord.fs.home();
    const theme = sdk.deskTheme();
    log(`theme ${theme.id || '-'} ${JSON.stringify(theme.desktopIcons)} ${sdk.direction()}`);
    const S = globalThis.L_shell || {};
    const skip = S['ws.onboard.skip'] && shownText(S['ws.onboard.skip']);
    if (skip) await press(skip);
    const def = sdk.deskIconsPrefs().on;
    step('the default is theme.json\'s', def === (theme.desktopIcons ? theme.desktopIcons.default === true : false), String(def));
    step('the desktop follows the default', iconShown() === def, String(iconShown()));
    await shot(`desktop, default ${def ? 'on' : 'off'}`);

    sdk.wm.open('settings', { args: { section: 'dock' } });
    await sleep(3000);
    const title = shownText(sdk.t('settings.deskIcons.title'));
    const label = shownText(sdk.t('settings.deskIcons.show'));
    step('Settings → Desktop & Dock has the Desktop icons section', !!title && !!label);
    const sw = label && switchOf(label);
    step('the section has its switch', !!sw);
    await shot('settings, the section');
    if (!sw) { log('done'); return; }

    const flip = async (want) => {
      await press(switchOf(shownText(sdk.t('settings.deskIcons.show'))));
      await sleep(800);
      const p = sdk.deskIconsPrefs();
      step(`the switch turns them ${want ? 'on' : 'off'}`, p.on === want, String(p.on));
      step(`stored for this theme only (${theme.id})`, (sdk.settings.get().desktopIcons?.on || {})[theme.id] === want);
      sdk.windows.get().forEach((w) => sdk.wm.minimize(w.id));
      await sleep(900);
      step(`the desktop ${want ? 'shows' : 'hides'} the icons`, iconShown() === want, String(iconShown()));
      await shot(`desktop, ${want ? 'on' : 'off'}`);
      sdk.wm.open('settings', { args: { section: 'dock' } });
      await sleep(1500);
    };
    await flip(!def);
    await shot(`settings, ${!def ? 'on' : 'off'}`);
    await flip(def);
    step('the Desktop folder is untouched', exists(`${home}/Desktop/notes.txt`) && exists(`${home}/Desktop/Photos`));
    log('done');
  })();
})();
