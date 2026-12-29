// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_defaults_scene: Settings → Default Apps' row for
// files of passwords (.kdbx), with another program that opens them installed: Passwords by itself, changed to that one, and back.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), rt = globalThis.__lordos.require('@lordos/runtime');
  const D = globalThis.__defaults, t = sdk.t, KDBX = 'application/x-keepass2';
  const log = (s) => lord.log(`APP-SCENE ${s}`), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok) => log(`${what} ${ok ? 'done' : 'missing'}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ids = (s) => { const out = [], walk = (n, up) => { if (!n) return; if (n.text === s && up && box(up)) out.push(up); for (let c = n.first; c; c = c.next) walk(c, n.id || up); }; for (const r of rt.hostRoots()) walk(r.node, 0); return out; };
  const mid = (id) => { const b = box(id); return b[1] + b[3] / 2; };
  const click = (id) => { const b = box(id), x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, x, y, 0); };
  const shot = async (n, name) => {
    await sleep(700);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    step(`shot ${n} ${name}`, !!(r && r.ok !== false));
  };
  const name = t('apps.passwords'), auto = t('prefs.defaults.automatic', { name });
  // the text in this row: Calendar's says "Automatic (…)" too
  const inRow = (s) => { const row = ids(t('prefs.defaults.cat.vault')).filter((id) => ids(s).some((x) => Math.abs(mid(x) - mid(id)) < 24))[0]; return row ? ids(s).find((x) => Math.abs(mid(x) - mid(row)) < 24) : null; };
  const choose = async (from, to) => { const at = inRow(from); if (!at) return false; click(at); await sleep(700); const a = ids(to), id = a[a.length - 1]; if (!id) return false; click(id); await sleep(700); return true; };
  (async () => {
    await sleep(2500);
    sdk.wm.open('settings', { args: { section: 'defaultapps' } });
    await sleep(2500);
    const w = sdk.windows.get().find((x) => x.app === 'settings');
    if (w) { sdk.wm.resize(w.id, 980, 780); sdk.wm.center(w.id); await sleep(900); }
    step('the row: Passwords by itself, with KeePassXC installed', !!inRow(auto) && !D.chosen.has(KDBX));
    await shot(1, 'the row');
    click(inRow(auto));
    await sleep(700);
    step('what can be chosen', ids('KeePassXC').length > 0 && ids(name).length > 0);
    await shot(2, 'what can be chosen');
    { const a = ids('KeePassXC'); click(a[a.length - 1]); await sleep(700); }
    step('changed to KeePassXC', !!inRow('KeePassXC') && D.chosen.get(KDBX) === 'org.keepassxc.KeePassXC.desktop');
    sdk.openFileWithApps('/nowhere/Work.kdbx', 'Work.kdbx');
    await sleep(500);
    step('it opens them, and Passwords doesn’t', D.launched.length === 1 && D.launched[0][0] === 'org.keepassxc.KeePassXC' && !sdk.windows.get().some((x) => x.app === 'passwords'));
    await shot(3, 'changed');
    step('and back', await choose('KeePassXC', t('prefs.defaults.automaticPlain')) && !!inRow(auto) && !D.chosen.has(KDBX));
  })().catch((e) => log(`error missing (${e && e.message})`)).then(() => log('done'));
})();
