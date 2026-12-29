// driver.js — goes after the theme bundle in tests/app_scene_headless.sh safe_settings_scene: a safe's settings (docs/SAFE-SETTINGS.md) over the
// safes' stand-in, which encrypts nothing. Every change is made from the window, and then what the stand-in has is looked at. Each picture has its texts
// measured too: one that is cut, or drawn over another, is "missing". Run it in es, ar and de, dark and light, with every official theme;
// SCENE_SIZE=1920x1080 SCENE_TIMEOUT=300. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), P = globalThis.__appScene, S = globalThis.__safeStandin;
  const log = (s) => lord.log(`APP-SCENE ${s}`), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const T = (k, v) => sdk.t(k, v).replace(/\u200f/g, '');
  const H = lord.fs.home(), GB = 1024 ** 3, F = `${H}/Documents/Papers.safe`;
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  let win = null;                                                           // the window's id
  const frame = () => sdk.wm.frame(sdk.windows.get().find((w) => w.id === win));
  // the places a text is at, in this window (its own, and what it puts over itself)
  const ids = (label, all) => {
    const out = [], f = win && !all ? frame() : null;
    for (const [raw, s] of P.texts) {
      if (s !== label) continue;
      const id = P.parent.get(raw), b = id && box(id);
      if (b && (!f || (b[0] >= f.x - 1 && b[0] < f.x + f.w && b[1] >= f.y - 1 && b[1] < f.y + f.h))) out.push(id);
    }
    return out.sort((a, b) => a - b);
  };
  const last = (label, all) => ids(label, all).pop() || null;
  const shown = (label, all) => ids(label, all).length > 0;
  const press = async (id, b = 0, wait = 450) => { if (!id) { log('nothing to press missing'); return false; } const l = box(id), x = l[0] + l[2] / 2, y = l[1] + l[3] / 2; for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, x, y, b); await sleep(wait); return true; };
  const click = async (key, v, wait) => { const id = last(T(key, v)); if (!id) log(`${key} missing`); return id ? press(id, 0, wait) : false; };
  const type = async (label, n) => { await press(last(label), 0, 220); P.type(n); await sleep(220); };
  const more = async (has, n) => { await press(last('•'.repeat(has)), 0, 220); P.type(n); await sleep(220); };           // a field that has some already
  const typeText = async (s) => { for (const c of s) { globalThis.__lordKey(30, 1, c, c, c.toLowerCase(), 0); globalThis.__lordKey(30, 0, c, '', c.toLowerCase(), 0); await sleep(25); } };
  const info = () => new Promise((r) => { sdk.safes.info(F).then(r, () => r(null)); });
  const kinds = async () => ((await info())?.ways || []).map((w) => w.kind).sort().join(' ');
  // every text of the window is whole: inside every box it is in, but the ones that say they cut (an ellipsis), and over no other text
  const whole = (name) => {
    const f = frame(), all = [], cut = [], over = [];
    let root = last(T('safes.cfg.ways')) || last(T(`safes.cfg.${page}`));
    for (let k = root; k && box(k) && box(k)[2] <= f.w + 1; k = P.parent.get(k)) root = k;
    for (const [raw, s] of P.texts) {
      const own = P.parent.get(raw), b = own && box(own);
      if (!b || !s.trim()) continue;
      const chain = [];
      let k = own;
      for (let i = 0; i < 90 && k && k !== root; i++) { k = P.parent.get(k); if (k) chain.push(k); }
      if (k !== root) continue;
      all.push([s, b, chain]);
      // (what is below the end of a page that scrolls is not cut: only to the sides)
      if (chain.some((c) => { const o = box(c); return o && (b[0] + b[2] > o[0] + o[2] + 1.5 || b[0] < o[0] - 1.5); })) cut.push(s.slice(0, 30));
    }
    if (!sheet) for (let i = 0; i < all.length; i++) for (let j = i + 1; j < all.length; j++) {
      const [, p] = all[i], [, q] = all[j];
      if (p[0] < q[0] + q[2] - 1 && q[0] < p[0] + p[2] - 1 && p[1] < q[1] + q[3] - 1 && q[1] < p[1] + p[3] - 1 && p[1] < f.y + f.h - 70 && q[1] < f.y + f.h - 70) over.push(`${all[i][0].slice(0, 20)} / ${all[j][0].slice(0, 20)}`);
    }
    log(`${name}: ${all.length} texts${cut.length ? `, missing part of: ${cut.join(' | ')}` : ''}${over.length ? `, missing room: ${over.join(' | ')}` : ''}${!all.length ? ' missing' : cut.length || over.length ? '' : ' whole, done'}`);
  };
  let n = 0, sheet = false, page = 'ways';
  const shot = async (name, inSheet = false) => {
    n++; sheet = inSheet;
    await sleep(500);
    if (win) whole(name);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${H}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const at = (w, ww, h) => { const W = lord.screen.width, HH = lord.screen.height; sdk.wm.setFrame(w, { x: Math.round((W - ww) / 2), y: Math.max(40, Math.round((HH - h) / 2) - 20), w: ww, h }); };
  const settingsWindows = () => sdk.windows.get().filter((w) => w.app === 'safe-settings');
  const goTo = async (s) => { page = s; await press(ids(T(`safes.cfg.${s}`))[0], 0, 500); };
  const reset = (safe) => S.add(F, { size: 100 * GB, used: 7.1 * GB, at: Date.now() - 86400e3 * 20, ...safe });
  const reopen = async (section = 'ways') => { for (const w of settingsWindows()) sdk.wm.close(w.id, true); await sleep(300); win = null; sdk.openSafeSettings(F, section); await sleep(900); win = settingsWindows()[0]?.id || null; page = section; if (win) at(win, 980, 800); await sleep(500); };

  (async () => {
    await sleep(2500);
    step('the stand-in is in this build', !!S && sdk.safesAvailable());
    if (!S) { log('done'); return; }
    S.set({ speed: 0.15, touchMs: 10 });
    reset({ key: 'YubiKey 5C NFC' });
    sdk.settings.set({ safes: { known: [F] } });

    // ---- from Files: one entry in its menu, and the i of the status bar ----
    S.openNow(F);
    const mount = sdk.safes.mountOf(F);
    sdk.wm.open('files', { new: true, args: { path: mount, view: 'icons', nonce: 1 } });
    await sleep(2500);
    const files = sdk.windows.get().filter((w) => w.app === 'files').pop();
    at(files.id, 1000, 640);
    await sleep(900);
    const OWN_SIDE = String(sdk.themes.current()) === 'luna';
    const ff = sdk.wm.frame(files), rtl = sdk.direction() === 'rtl';
    const row = ids('Papers', true).filter((i) => { const b = box(i); return b[1] > ff.y + 60 && (rtl ? b[0] + b[2] > ff.x + ff.w - 210 : b[0] < ff.x + 210); }).pop();
    if (!OWN_SIDE) {
      await press(row, 2, 700);
      step('the menu has one entry for it', ids(T('safes.menu.settings'), true).length === 1 && shown(T('safes.menu.close'), true));
      await shot('files-menu');
      await press(last(T('safes.menu.settings'), true), 0, 900);
      step('it opens the window', settingsWindows().length === 1);
    }
    // the i: the "i" by itself, at the start of the status bar
    sdk.wm.focus(files.id);
    await sleep(300);
    await press(last('i', true), 0, 900);
    step('the i of the status bar opens the same one', settingsWindows().length === 1);
    for (const w of sdk.windows.get().filter((x) => x.app === 'files')) sdk.wm.close(w.id, true);

    // ---- keys and password ----
    await reopen();
    step('what opens it now', shown('YubiKey 5C NFC') && shown(T('safes.cfg.oneKey')) && shown(T('safes.cfg.recovery.sub')));
    await shot('ways');
    // the key and also a password
    await press(ids(T('safes.cfg.mode.either'))[0]);
    step('it says what will change', shown(T('safes.cfg.will')));
    await shot('pick');
    await click('safes.cfg.continue', null, 700);
    await type(T('safes.cfg.password.new'), 17); await type(T('safes.repeat'), 15);
    await click('safes.cfg.finish', null, 500);
    step('two different ones are refused before anything is sent', shown(T('safes.err.mismatch')) && (await kinds()) === 'key recovery');
    await more(15, 2);
    await shot('assistant-add', true);
    await click('safes.cfg.finish', null, 900);
    step('the password was added', (await kinds()) === 'key password recovery', await kinds());
    step('and the window says either one', ids(T('safes.cfg.mode.either.line')).length > 0);
    await shot('either');

    // another password: the old one goes when the new one has opened it
    await click('safes.new.change', null, 700);
    await type(T('passwords.method.password'), 17); await type(T('safes.cfg.password.new'), 19); await type(T('safes.repeat'), 19);
    await shot('password', true);
    await click('safes.cfg.next', null, 900);
    step('the new one was added first', (await info()).ways.filter((w) => w.kind === 'password').length === 2);
    await type(T('safes.cfg.password.new'), 17);
    await click('safes.cfg.password.go', null, 700);
    step('the old one, typed again, is not the new one', shown(T('safes.err.wrong')) && (await info()).ways.filter((w) => w.kind === 'password').length === 2);
    await shot('password-again', true);
    await type(T('safes.cfg.password.new'), 19);
    await click('safes.cfg.password.go', null, 900);
    step('with the new one, the old one goes', (await kinds()) === 'key password recovery' && !shown(T('safes.cfg.password.once')));
    reset({ key: 'YubiKey 5C NFC', length: 17 });
    await reopen();

    // from either to the password alone
    await press(ids(T('safes.cfg.mode.password'))[0]);
    await click('safes.cfg.continue', null, 700);
    step('it asks for the recovery key first', shown(T('safes.cfg.recovery.have')));
    await shot('assistant-recovery', true);
    await click('safes.cfg.next', null, 500);
    await type(T('passwords.method.password'), 12);
    await click('safes.cfg.finish', null, 700);
    step('what stays has to open it', shown(T('safes.err.wrong')) && (await kinds()) === 'key password recovery');
    await type(T('passwords.method.password'), 17);
    await shot('assistant-remove', true);
    await click('safes.cfg.finish', null, 900);
    step('the key went, and only it', (await kinds()) === 'password recovery', await kinds());

    // and to a key alone
    await press(ids(T('safes.cfg.mode.key'))[0]);
    await click('safes.cfg.continue', null, 600);
    await click('safes.cfg.next', null, 500);
    await type(T('passwords.method.password'), 17);
    await click('safes.cfg.next', null, 900);
    step('the key is there before the password goes', (await kinds()) === 'key password recovery', await kinds());
    await click('safes.cfg.finish', null, 900);
    step('the password went', (await kinds()) === 'key recovery', await kinds());

    // one key
    reset({ key: 'YubiKey 5C NFC', length: 14 });
    await reopen();
    await click('safes.cfg.look', null, 600);
    step('a key has its own sheet', shown(T('safes.cfg.key.pin')) && shown(T('safes.cfg.key.remove')));
    await shot('key', true);
    await click('safes.cfg.key.askPin', null, 600);
    await type(T('safes.cfg.pin.field'), 6); await type(T('passwords.method.password'), 14);
    await shot('ask-pin', true);
    await click('safes.cfg.next', null, 900);
    step('the same key, once more', (await info()).ways.filter((w) => w.kind === 'key').length === 2);
    await type(T('safes.cfg.pin.field'), 6);
    await shot('ask-pin-again', true);
    await click('safes.cfg.pin.go', null, 900);
    step('and the way of before went', (await info()).ways.filter((w) => w.kind === 'key').length === 1);
    // the recovery key
    await click('safes.ways.replace', null, 600);
    await type(T('passwords.method.password'), 14);
    await click('cloud.crypt.create', null, 900);
    step('the new recovery key is shown', shown(T('safes.recovery.nobody')));
    await shot('recovery', true);
    const code = ['7KQ2M', 'XW4TB', '9HRF3', 'C8VNZ', 'P5D1J', 'G6YSE', '2TKMA', 'R4BXQ'], asked = [...P.texts.values()].map((x) => [1, 2, 3, 4, 5, 6, 7, 8].find((k) => x === T('safes.recovery.type', { n: k }))).find(Boolean);
    await press(last('XXXXX')); await typeText(code[(asked || 1) - 1]);
    await sleep(300);
    await click('passwords.recovery.done', null, 700);
    step('written down, it goes', !shown(T('safes.recovery.nobody')));

    // ---- when it closes ----
    await reopen('closing');
    await shot('closing');
    const lock = last(T('safes.closing.lock')), row2 = lock && P.parent.get(P.parent.get(lock));
    const l = box(row2);
    if (l) { const x = rtl ? l[0] + 36 : l[0] + l[2] - 36, y = l[1] + l[3] / 2; const hit = [...new Set([...P.parent.keys()])].filter((i) => { const b = box(i); return b && b[2] < 60 && b[2] > 20 && b[3] < 36 && x >= b[0] && x <= b[0] + b[2] && y >= b[1] && y <= b[1] + b[3]; })[0]; await press(hit, 0, 500); }
    step('nothing changes until Save', (await info()).closing.lock === false && shown(T('safes.cfg.save')));
    await click('safes.cfg.save', null, 500);
    step('then it does', (await info()).closing.lock === true && !shown(T('safes.cfg.save')));

    // ---- its file ----
    await goTo('file');
    step('open, its name waits', shown(T('safes.cfg.file.openWhy')));
    await shot('file-open');
    await click('safes.cfg.closeNow', null, 900);
    step('Close It Now closes it', shown(T('safes.state.closed')) && !shown(T('safes.cfg.file.openWhy')));
    await press(ids('Papers').pop(), 0, 300);
    globalThis.__lordKey(107, 1, 'End', '', 'End', 0); globalThis.__lordKey(107, 0, 'End', '', 'End', 0);
    await typeText('2');
    await sleep(300);
    await shot('file-closed');
    await click('safes.cfg.file.rename', null, 900);
    const there = (p) => { try { lord.fs.stat(p); return true; } catch (e) { return false; } };
    step('its file has the new name', there(`${H}/Documents/Papers2.safe`) && !there(F), sdk.settings.get().safes.known.join(' '));
    step('and the list of safes follows', sdk.settings.get().safes.known.includes(`${H}/Documents/Papers2.safe`));
    step('and so does the window', shown('Papers2'));
    await shot('file-renamed');
    // to another folder, and never over a file that is there
    lord.fs.write(`${H}/Documents/2026/Papers2.safe`, 'another one');
    await click('safes.cfg.file.move', null, 1200);
    step('the folder is chosen in a dialog', shown(T('safes.cfg.file.moveTitle')));
    await shot('file-move', true);
    await press(last('2026'), 0, 500);
    await press(last(T('shell.picker.chooseFolder')), 0, 900);
    step('a file with that name there is not touched', shown(T('safes.err.exists')) && lord.fs.read(`${H}/Documents/2026/Papers2.safe`, 'text') === 'another one' && there(`${H}/Documents/Papers2.safe`));
    lord.fs.rename(`${H}/Documents/2026/Papers2.safe`, `${H}/Documents/2026/other.txt`);
    await click('safes.cfg.file.move', null, 1200);
    await press(last('2026'), 0, 500);
    await press(last(T('shell.picker.chooseFolder')), 0, 1500);
    step('it moves, and the window with it', there(`${H}/Documents/2026/Papers2.safe`) && !there(`${H}/Documents/Papers2.safe`) && sdk.settings.get().safes.known.includes(`${H}/Documents/2026/Papers2.safe`) && shown('~/Documents/2026/Papers2.safe'));
    await shot('file-moved');
    lord.fs.rename(`${H}/Documents/2026/Papers2.safe`, `${H}/Documents/Papers2.safe`);
    lord.fs.rename(`${H}/Documents/Papers2.safe`, F);
    sdk.settings.set({ safes: { known: [F] } });

    // ---- copies ----
    reset({ key: 'YubiKey 5C NFC', at: Date.now() - 86400e3 * 20 });
    await reopen('care');
    step('its last copy, and one from before the last change', shown(T('safes.cfg.copies.copied')) && shown(T('safes.cfg.copies.old')));
    await shot('care');

    // ---- narrow ----
    await reopen();
    at(win, 520, 800);
    await sleep(600);
    await shot('narrow');

    // ---- only this computer's own person ----
    await reopen();
    globalThis.SCENE_NO_KEYBOARD = true;                                       // somebody at the remote desktop: lord.secret.usable() says no
    await sleep(2000);
    step('from a remote desktop it says why', shown(T('safes.cfg.afar')));
    await click('safes.cfg.look', null, 500);
    step('a key can still be looked at', shown(T('safes.cfg.key.added')));
    await click('files.close', null, 400);
    await click('safes.ways.addPassword', null, 500);
    step('and a button of a change rests', !shown(T('safes.cfg.after')));
    await shot('afar');
    const why = async (p) => { try { const r = await p; return r === false ? 'false' : 'went'; } catch (e) { return e.code; } };
    const ask = { addWay: () => sdk.safes.addWay(F, { kind: 'password', proof: 'key' }, {}), removeWay: () => sdk.safes.removeWay(F, { id: 'k0', proof: 'recovery' }, {}),
      newRecovery: () => sdk.safes.newRecovery(F, { proof: 'key' }, {}), setClosing: () => sdk.safes.setClosing(F, { sleep: false, lock: false, idle: 0 }) };
    for (const c of Object.keys(ask)) step(`${c} is refused there`, ['afar', 'false'].includes(await why(ask[c]())));
    step('opening and closing are not', (await why(sdk.safes.open(F, { way: 'key' }, {}))) === 'went' && (await why(sdk.safes.close(F))) === 'went');
    globalThis.SCENE_NO_KEYBOARD = false;
    // an AI agent's input
    const was = lord.hands && lord.hands.injecting;
    if (lord.hands) {
      lord.hands.injecting = () => true;
      for (const c of Object.keys(ask)) step(`${c} is refused to an agent`, ['refused', 'false'].includes(await why(ask[c]())));
      const before = settingsWindows().length;
      step('and so is the window', sdk.openSafeSettings(`${H}/Documents/Keys.safe`) === false && settingsWindows().length === before);
      lord.hands.injecting = was;
    }
    step('nothing of that was made', (await kinds()) === 'key recovery', await kinds());
    log('done');
  })().catch((e) => { log(`stopped missing (${e && e.stack ? e.stack.split('\n').slice(0, 3).join(' | ') : e})`); log('done'); });
})();
