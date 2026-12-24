// driver.js — goes after the theme bundle in tests/app_scene_headless.sh safes_scene: the screens of safes
// (docs/ENCRYPTED-DISKS.md 4 and 5) over the stand-in: Files' sidebar and icons, New safe, its recovery key, opening with
// a password and with a security key, something using it, the ways to open, when it closes, and Passwords → Safes with
// the desktop's own prompt over it. Run it in es, ar and every official
// theme, dark and light; SCENE_SIZE=1920x1080 SCENE_TIMEOUT=240. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const ids = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); const b = id && box(id); if (b) out.push(id); } return out.sort((a, b) => a - b); };
  const last = (label) => ids(label).pop() || null;
  // a row of Files' sidebar: the one farthest to its side (a theme that draws its own sidebar has none: null)
  const OWN_SIDE = String(sdk.themes.current()) === 'luna';
  const row = (label) => {
    if (OWN_SIDE) return null;
    const w = (sdk.windows.get() || []).filter((x) => x.app === 'files').pop(), f = w && sdk.wm.frame(w);
    const rtl = sdk.direction() === 'rtl';
    return ids(label).filter((id) => { const b = box(id); return f && b[3] <= 28 && (rtl ? b[0] + b[2] > f.x + f.w - 210 : b[0] < f.x + 210) && b[1] > f.y + 60; })[0] || null;
  };
  const rowMenu = async (label, kind, key) => { const r = row(label); if (!r) { sdk.askSafe(kind, `${H}/Documents/${label}.safe`); await sleep(1200); return false; } await click(r, 2); if (key) await click(last(T(key)), 0, 1200); return true; };
  const shown = (label) => ids(label).length > 0;
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const center = (id) => { const b = box(id); return [b[0] + b[2] / 2, b[1] + b[3] / 2]; };
  const click = async (id, b = 0, wait = 500) => { if (!id) { log('nothing to press missing'); return; } const p = center(id); ev('move', id, ...p, b); ev('down', id, ...p, b); ev('up', id, ...p, b); await sleep(wait); };
  const T = (k, v) => sdk.t(k, v).replace(/\u200f/g, '');         // as pre.js keeps the texts
  const H = lord.fs.home();
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(600);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${H}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const place = (w, wd = 1100, ht = 760) => { if (!w) return; sdk.wm.resize(w.id, wd, ht); sdk.wm.center(w.id); sdk.wm.focus(w.id); };
  const typeInto = async (label, chars) => { await click(last(label), 0, 200); const ok = P.type(chars); await sleep(200); return ok; };
  (async () => {
    await sleep(2500);
    const S = globalThis.__safeStandin;
    step('the stand-in is in this build', !!S && sdk.safesAvailable());
    if (!S) { log('done'); return; }
    S.set({ speed: 0.6, touchMs: null });
    S.add(`${H}/Documents/Papers.safe`, { length: 12, key: 'YubiKey 5C NFC', size: 20 * 1024 ** 3, used: 3 * 1024 ** 3 });
    S.add(`${H}/Documents/Keys.safe`, { length: 14, kept: true, size: 5 * 1024 ** 3 });
    sdk.settings.set({ safes: { known: [`${H}/Documents/Papers.safe`, `${H}/Documents/Keys.safe`] } });
    sdk.wm.open('files', { new: true, args: { path: `${H}/Documents`, view: 'icons', nonce: 1 } });
    await sleep(2500);
    place((sdk.windows.get() || []).filter((w) => w.app === 'files').pop());
    await sleep(1200);
    step('the sidebar lists both safes (not in a theme that draws its own)', OWN_SIDE || (!!row('Papers') && !!row('Keys')));
    // the menu of the folder
    const list = last('list.txt') || last('list');
    // the empty space under the icons: the items' scrolling content
    let bg = list;
    for (let i = 0; i < 12 && bg && !(box(bg) && box(bg)[2] > 600); i++) bg = P.parent.get(bg);
    const b = box(bg);
    ev('down', bg, b[0] + b[2] * 0.45, b[1] + b[3] - 40, 2); ev('up', bg, b[0] + b[2] * 0.45, b[1] + b[3] - 40, 2);
    await sleep(600);
    const newRow = last(T('safes.menu.new'));
    step('the folder offers New Safe', !!newRow);
    await shot('01-files-menu');
    if (newRow) await click(newRow); else { log('done'); return; }

    // New safe
    await sleep(700);
    step('New Safe is open', shown(T('safes.new.title')) && shown(T('safes.new.keep')));
    await click(last(T('passwords.method.fido')));
    await typeInto(T('passwords.method.password'), 15);
    await typeInto(T('safes.repeat'), 15);
    await shot('02-new-safe');
    await click(last(T('cloud.crypt.create')), 0, 1200);
    step('it asks for the touch', shown(T('passwords.fido.touch')));
    await shot('03-new-safe-touch');
    S.touch();
    await sleep(2500);
    step('the recovery key shows', shown(T('safes.recovery.nobody')));
    await shot('04-recovery-key');
    // the group asked, typed back
    const asked = [...P.texts.values()].map((s) => [1, 2, 3, 4, 5, 6, 7, 8].find((k) => s === T('safes.recovery.type', { n: k }))).find(Boolean);
    const code = ['7KQ2M', 'XW4TB', '9HRF3', 'C8VNZ', 'P5D1J', 'G6YSE', '2TKMA', 'R4BXQ'];
    await click(last('XXXXX'));
    for (const c of code[(asked || 1) - 1]) { globalThis.__lordKey(30, 1, c, c, c.toLowerCase(), 0); globalThis.__lordKey(30, 0, c, '', c.toLowerCase(), 0); await sleep(30); }
    await sleep(400);
    step('the group typed back is taken', shown('✓'));
    await shot('05-recovery-key-typed');
    await click(last(T('passwords.recovery.done')), 0, 1500);

    // opening with a password
    const go = async (name) => { sdk.wm.open('files', { new: true, args: { path: `${H}/Documents`, safe: `${H}/Documents/${name}.safe`, nonce: Date.now() } }); await sleep(1800); place((sdk.windows.get() || []).filter((w) => w.app === 'files').pop()); await sleep(900); };
    for (const w of sdk.windows.get()) sdk.wm.close(w.id, true);
    // what a safe takes: the list, the status bar and Get Info, never its maximum as its size
    const said = (s) => [...P.texts.values()].some((x) => String(x).includes(s));
    const GB = 1024 ** 3, gb = (n) => `${sdk.formatNumber(n)} GB`, closedText = T('safes.space.closed', { used: sdk.formatBytes(7.1 * GB), max: sdk.formatBytes(100 * GB) });
    sdk.wm.open('files', { new: true, args: { path: `${H}/Documents`, view: 'list', nonce: Date.now() } });
    await sleep(1800);
    place((sdk.windows.get() || []).filter((w) => w.app === 'files').pop());
    await sleep(900);
    step('the list says what it takes', said(sdk.formatBytes(7.1 * GB)) && !shown(sdk.formatBytes(100 * GB)));
    const item = last('Papers.safe') || last('Papers');
    await click(item);
    step('the status bar says both', said(closedText));
    await shot('05b-list');
    await click(item, 2, 700);
    await click(last(T('files.menu.getInfo')), 0, 1500);
    step('Get Info has the bar', shown(closedText));
    await shot('05c-get-info');
    for (const w of sdk.windows.get()) sdk.wm.close(w.id, true);
    await go('Papers');
    step('Open asks', shown(T('safes.open.title', { name: 'Papers' })));
    P.type(12);
    await shot('06-open-password');
    await click(last(T('passwords.method.fido')));
    await shot('07-open-security-key');
    await click(last(T('files.menu.open')), 0, 900);
    step('Touch it now', shown(T('passwords.fido.touch')));
    await shot('08-open-touch');
    S.touch();
    await sleep(1800);
    step('it opens as a folder', shown('Contract.odt') || shown('Contract'));
    await shot('09-open-in-files');

    step('the status bar and the sidebar say how much is used', said(T('safes.space.open', { used: sdk.formatBytes(6.9 * GB), max: sdk.formatBytes(97.9 * GB) })));

    // something is using it
    S.set({ busy: { [`${H}/Documents/Papers.safe`]: [{ app: 'LibreOffice Writer', file: 'Contract.odt' }, { app: 'Terminal', file: '' }] } });
    sdk.askSafe('close', `${H}/Documents/Papers.safe`);
    await sleep(1500);
    step('it says who is using it', shown(T('safes.busy.title', { name: 'Papers' })) && shown(T('safes.busy.has', { app: 'LibreOffice Writer', file: 'Contract.odt' })));
    await shot('10-in-use');
    await click(last(T('safes.busy.leave')));
    // the row's menu, with the ways and the closing
    if (await rowMenu('Papers', 'ways')) { await shot('11-sidebar-menu'); await click(last(T('safes.menu.ways')), 0, 1200); }
    step('its ways are listed', shown('YubiKey 5C NFC') && shown(T('safes.ways.addKey')));
    await shot('12-ways');
    await click(last(T('safes.ways.addPassword')), 0, 700);
    await typeInto(T('passwords.method.password'), 14);
    await shot('13-ways-add-password');
    // (a theme's own toolbar may say Back too: the sheet's is the lowest)
    await click(ids(T('files.menu.back')).sort((a, b) => box(a)[1] - box(b)[1]).pop(), 0, 700);
    await click(last(T('files.close')), 0, 700);
    await rowMenu('Papers', 'closing', 'safes.menu.closing');
    step('when it closes', shown(T('safes.closing.sleep')));
    await shot('14-when-it-closes');
    await click(last(T('files.close')), 0, 600);

    // made smaller: from the menu of the file of a closed one
    if (!OWN_SIDE) {
      S.set({ busy: {} });
      await sdk.safes.close(`${H}/Documents/Papers.safe`).catch(() => {});
      await sleep(600);
      S.set({ shrinkMs: 500 });
      await click(row('Papers'), 2);
      step('the menu of a closed one has it', shown(T('safes.menu.smaller')));
      await shot('14b-menu-smaller');
      await click(last(T('safes.menu.smaller')), 0, 1200);
      step('Make It Smaller says what it does', said(T('safes.smaller.how', { name: 'Papers' })));
      P.type(12);
      await shot('14c-smaller');
      await click(last(T('safes.smaller.go')), 0, 1600);
      step('it says how far it is', [...P.texts.values()].some((s) => String(s).startsWith(T('safes.smaller.copying', { done: '#', total: '#' }).split('#')[0].slice(0, 6))));
      await shot('14d-smaller-copying');
      S.set({ shrinkMs: 40 });
      await sleep(3500);
      step('it is ready, and the old one stays', said(T('safes.smaller.keep', { name: 'Papers' })));
      await shot('14e-smaller-done');
      await click(last(T('files.close')), 0, 600);
      // open again, for what follows
      await go('Papers');
      P.type(12);
      await sleep(400);                                            // the button wakes up with what is typed
      await click(last(T('files.menu.open')), 0, 3000);
      // closed with a lot of free space in its file: said once
      S.set({ spare: 60 * 1024 ** 3 });
      await sdk.safes.close(`${H}/Documents/Papers.safe`);
      await sleep(900);
      step('a large free end is said, with how much', said(T('safes.smaller.offer', { name: 'Papers', size: sdk.formatBytes(60 * GB) })));
      await shot('14f-offer');
      // a damaged one: its files copied out
      S.set({ damaged: [`${H}/Documents/Papers.safe`], shrinkMs: 500 });
      await go('Papers');
      P.type(12); await sleep(400);
      await click(last(T('files.menu.open')), 0, 1500);
      step('it offers its files', shown(T('safes.rescue.ask')));
      await shot('14h-damaged');
      await click(last(T('safes.rescue.ask')), 0, 1200);
      P.type(12); await sleep(400);
      step('it says where, and that they will not be encrypted', shown(T('safes.rescue.why')) && shown(T('safes.rescue.where')));
      await shot('14i-rescue');
      await click(last(T('safes.rescue.go')), 0, 2000);
      await shot('14j-rescuing');
      S.set({ shrinkMs: 40 });
      await sleep(4500);
      step('what came out, and what did not', shown(T('safes.rescue.doubt')) && shown(T('safes.rescue.delete')));
      await shot('14k-rescued');
      await click(last(T('files.close')), 0, 700);
      S.set({ damaged: [] });
      // programs wait while its file is made longer: said after a second and a half, and gone a while after
      globalThis.__lordSafe(0, 'growing', JSON.stringify({ path: `${H}/Documents/Papers.safe` }));
      await sleep(2200);
      step('it says why it is slow', said(T('safes.room.grows.title', { name: 'Papers' })));
      await shot('14g-making-room');
      globalThis.__lordSafe(0, 'grown', JSON.stringify({ path: `${H}/Documents/Papers.safe` }));
      await sleep(6500);
      step('and that goes away', !sdk.notifications.get().some((x) => x.title === sdk.t('safes.room.grows.title', { name: 'Papers' })));
      S.set({ spare: 0 });
      // open again, for what follows
      await go('Papers');
      P.type(12);
      await sleep(400);                                            // the button wakes up with what is typed
      await click(last(T('files.menu.open')), 0, 3000);
    }

    // Passwords → Safes, and the desktop's prompt over it
    for (const w of sdk.windows.get()) sdk.wm.close(w.id, true);
    sdk.wm.open('passwords');
    await sleep(2500);
    place(sdk.windows.get().find((w) => w.app === 'passwords'), 1120, 760);
    await sleep(900);
    await click(last(T('safes.list.title')), 0, 900);
    step('each safe has its space', [...P.texts.values()].some((s) => s === T('safes.space.closed', { used: sdk.formatBytes(1.9 * 1024 ** 3), max: sdk.formatBytes(20 * 1024 ** 3) })));
    step('Passwords lists the safes', shown(T('safes.list.show')) && shown(T('safes.list.kept')));
    await shot('15-passwords-safes');
    // the disk below has less room than they may still take
    globalThis.__sceneLow = true;
    await sleep(12000);
    step('it warns, with words', said(T('safes.space.below', { free: sdk.formatBytes(6.2 * GB) })));
    await shot('15b-passwords-low');
    globalThis.__sceneLow = false;
    sdk.askSafe('open', `${H}/Documents/Keys.safe`);
    await sleep(1500);
    step('the desktop asks, with Open with Passwords', shown(T('safes.open.withPasswords')));
    await shot('16-passwords-open');
    await click(last(T('files.cancel')), 0, 600);
    await click(last(T('safes.list.kept')), 0, 1200);
    step('the item with its password', shown(T('passwords.field.safe_file')));
    await shot('17-passwords-item');
    sdk.askSafe('new');
    await sleep(1500);
    step('New Safe from Passwords', shown(T('safes.new.title')));
    await shot('18-passwords-new');
    // its list and its folder dialog are drawn over it
    await click([20, 10, 5, 2].map(gb).map((s) => last(T('safes.new.suggested', { size: s }))).find(Boolean), 0, 700);
    step('the sizes open over the sheet', shown(gb(5)));
    await shot('19-passwords-new-sizes');
    await click(last(gb(5)), 0, 600);
    step('a size is chosen', shown(gb(5)) && !shown(gb(2)));
    await click(last(T('safes.new.change')), 0, 1500);
    step('the folder dialog too', shown(T('safes.new.pick')));
    await shot('20-passwords-new-folder');
    sdk.wm.focus(sdk.windows.get()[0]?.id);
    globalThis.__lordKey(1, 1, 'Escape', '', 'Escape', 0); globalThis.__lordKey(1, 0, 'Escape', '', 'Escape', 0); await sleep(700);
    step('Escape closes the dialog and not the sheet', !shown(T('safes.new.pick')) && shown(T('safes.new.title')));
    await click(last(T('files.cancel')), 0, 600);
    // no keyboard of this computer: no field at all
    globalThis.SCENE_NO_KEYBOARD = true;
    sdk.refreshPasswordKind();
    sdk.askSafe('open', `${H}/Documents/Keys.safe`);
    await sleep(1500);
    step('without this computer\'s keyboard it says so, and shows no field', shown(T('safes.noKeyboard')));
    await shot('21-no-keyboard');
    log('done');
  })().catch((e) => { log(`stopped missing (${e && e.stack ? e.stack.split('\n').slice(0, 3).join(' | ') : e})`); log('done'); });
})();
