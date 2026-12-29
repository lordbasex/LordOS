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
  // the one that can be pressed, and the lowest of two (a field is under the choice with its name): what is in more boxes as large as the window is in a sheet over it
  const over = (i) => { const f = win && frame(); let c = 0; if (f) for (let k = i; k; k = P.parent.get(k)) { const b = box(k); if (b && b[2] >= f.w - 4 && b[3] >= f.h - 60) c++; } return c; };
  const last = (label, all) => { const l = ids(label, all).map((i) => [over(i), i]), top = Math.max(0, ...l.map((x) => x[0])); return l.filter((x) => x[0] === top).map((x) => x[1]).sort((a, b) => box(a)[1] - box(b)[1]).pop() || null; };
  const shown = (label, all) => ids(label, all).length > 0;
  const press = async (id, b = 0, wait = 450) => { if (!id) { log('nothing to press missing'); return false; } const l = box(id), x = l[0] + l[2] / 2, y = l[1] + l[3] / 2; for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, x, y, b); await sleep(wait); return true; };
  // (a computer that is busy takes its time)
  const until = async (f, ms = 6000) => { for (let i = 0; i < ms / 150 && !f(); i++) await sleep(150); return !!f(); };
  const found = async (label, all) => { await until(() => last(label, all), 4000); return last(label, all); };
  const click = async (key, v, wait) => { await until(() => last(T(key, v)), 4000); const id = last(T(key, v)); if (!id) log(`${key} missing`); return id ? press(id, 0, wait) : false; };
  // (in Arabic a step of the list is called what the field is: beside its number or its tick, it isn't the field)
  const marks = () => [...P.texts].filter(([, s]) => /^([1-9]|✓|–)$/.test(s)).map(([raw]) => box(P.parent.get(raw))).filter(Boolean);
  const isStep = (i) => { const b = box(i); return marks().some((m) => m[1] < b[1] + b[3] && b[1] < m[1] + m[3] && Math.min(Math.abs(b[0] - m[0] - m[2]), Math.abs(m[0] - b[0] - b[2])) < 30); };
  const fieldOf = (label) => { const l = ids(label), f = l.filter((i) => !isStep(i)); if (!f.length || f.length === l.length) return last(label); const m = Math.max(...f.map(over)); return f.filter((i) => over(i) === m).sort((a, b) => box(a)[1] - box(b)[1]).pop(); };
  const type = async (label, n) => { await until(() => last(label), 4000); await press(fieldOf(label), 0, 220); P.type(n); await sleep(220); };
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
  const reopen = async (section = 'ways') => { for (const w of settingsWindows()) sdk.wm.close(w.id, true); await sleep(300); win = null; sdk.openSafeSettings(F, section); await sleep(900); win = settingsWindows()[0]?.id || null; page = section; if (win) at(win, 980, S.next ? 980 : 800); await sleep(500); };

  // the new recovery key written down: the group it asks for, typed back. turn: how many were made before (the stand-in's go round)
  let keysMade = 0;
  const there = (p) => { try { lord.fs.stat(p); return true; } catch (e) { return false; } };
  const noted = async () => {
    const C = ['7KQ2M', 'XW4TB', '9HRF3', 'C8VNZ', 'P5D1J', 'G6YSE', '2TKMA', 'R4BXQ'], asked = [...P.texts.values()].map((x) => [1, 2, 3, 4, 5, 6, 7, 8].find((k) => x === T('safes.recovery.type', { n: k }))).find(Boolean) || 1;
    await press(last('XXXXX', true)); await typeText(C[(asked - 1 + keysMade++) % 8]);
    await sleep(300);
    await press(await found(T('passwords.recovery.done'), true), 0, 700);
  };
  const why = async (p) => { try { const r = await p; return r === false ? 'false' : 'went'; } catch (e) { return e.code; } };

  // ---- with the optional calls (nextcalls.js) ----
  const next = async () => {
    const says = (x) => [...P.texts].some(([raw, y]) => String(y).includes(x) && box(P.parent.get(raw)));
    const X = S.next, D = 'YubiKey 5C NFC', set = (...w) => { reset({}); X.set(F, [...w, { id: 'r', kind: 'recovery', added: Date.now() - 86400e3 * 20 }]); };
    const PW = () => T('passwords.method.password'), NEW = () => T('safes.cfg.password.new'), REC = 'XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX';
    X.keys = { [D]: { pin: 0, tries: 8 }, 'Spare key': { pin: 6, tries: 8 } };
    X.fail('begin', null);

    // the key alone → both together
    set({ id: 'k', kind: 'key', label: D, dev: D, pin: false });
    await reopen();
    step('what each opens with is said', says(`${T('safes.cfg.added', { date: sdk.formatDate(new Date(), 'numeric') })} · ${T('safes.cfg.key.touch')}`));
    await shot('n-ways');
    await press(ids(T('safes.cfg.mode.both'))[0]);
    step('the two together can be chosen', shown(T('safes.cfg.recovery.aloneBoth')));
    await shot('n-pick');
    await click('safes.cfg.continue', null, 700);
    step('it is confirmed once, at the start', shown(T('safes.cfg.prove.why')));
    await shot('n-prove', true);
    await click('safes.cfg.next', null, 900);
    await type(REC, 12);
    await click('safes.cfg.next', null, 700);
    step('a wrong recovery key is said, and it stays there', shown(T('safes.err.wrong')) && shown(T('safes.cfg.recovery.type')));
    await type(REC, 47);
    await shot('n-recovery', true);
    await click('safes.cfg.next', null, 700);
    await type(NEW(), 16); await type(T('safes.repeat'), 16);
    step('a key without a PIN: said, and one is offered', shown(T('safes.sk.bare')) && shown(T('safes.sk.bareBoth')) && shown(T('safes.sk.set')));
    await shot('n-bare', true);
    await click('safes.sk.without', null, 300);
    await shot('n-join', true);
    await click('safes.cfg.next', null, 900);
    step('what is new is beside what there was', (await kinds()) === 'both key recovery', await kinds());
    await type(PW(), 15);
    await click('safes.cfg.finish', null, 800);
    step('a wrong password takes nothing off', shown(T('safes.err.wrong')) && (await kinds()) === 'both key recovery');
    await type(PW(), 16);
    await shot('n-finish', true);
    await click('safes.cfg.finish', null, 900);
    step('then only the two together open it', (await kinds()) === 'both recovery', await kinds());
    step('a key without a PIN is said', shown(T('safes.cfg.noPin')));
    await shot('n-both');
    await click('files.close', null, 300);

    // one key more: the password isn't chosen again
    X.plugged = 'Spare key';
    await click('safes.cfg.addKey', null, 600);
    X.plugged = D;
    await type(PW(), 16); await click('safes.cfg.next', null, 900);
    step('it joins the password that was typed', shown(T('safes.cfg.joins.same')));
    step('the key that was just used isn\'t taken for the new one: the other one is asked for', shown(T('safes.sk.other')) && !shown(T('safes.sk.bare')));
    await shot('n-other', true);
    await click('files.cancel', null, 1200);
    step('Cancel takes off what was added', (await info()).ways.filter((w) => w.kind === 'both').length === 1, String((await info()).ways.length));
    await click('safes.cfg.addKey', null, 600);
    await type(PW(), 16); await click('safes.cfg.next', null, 900);
    await until(() => shown(T('safes.sk.other')));
    X.plugged = 'Spare key';
    await until(() => shown(T('safes.sk.pinWhy')));
    step('the other one is there, and it has a PIN: it has to be typed', shown(T('safes.sk.here')) && shown(T('safes.sk.pinWhy')));
    await press(await found(T('safes.cfg.name.hint'))); await typeText('Spare key');
    await type(T('safes.cfg.pin.field'), 5);
    await click('safes.cfg.next', null, 900);
    step('a wrong PIN says how many tries are left', shown(`${T('safes.err.pin')} ${T('safes.pinLeft', { count: 7 })}`));
    await type(T('safes.cfg.pin.field'), 6);
    await shot('n-more', true);
    await click('safes.cfg.next', null, 900);
    await type(PW(), 16); await type(T('safes.cfg.pin.field'), 6);
    await click('safes.cfg.finish', null, 900);
    step('two keys, each with the password', (await kinds()) === 'both both recovery' && shown('Spare key'), await kinds());
    await shot('n-two');

    // another password: no spare has to be there
    X.plugged = D;
    await click('safes.new.change', null, 600);
    await type(PW(), 16); await type(NEW(), 16); await type(T('safes.repeat'), 16);
    await click('safes.cfg.next', null, 700);
    step('the same one: said, and nothing changes', shown(T('safes.cfg.password.same')) && !X.at && X.ways(F).filter((w) => w.kind === 'both').length === 2);
    await shot('n-password-same', true);
    await type(NEW(), 18); await type(T('safes.repeat'), 18);
    await shot('n-password', true);
    await click('safes.cfg.next', null, 1100);
    await type(PW(), 18);
    await shot('n-password-again', true);
    await click('safes.cfg.password.go', null, 900);
    step('both keys go on with the new one', X.ways(F).filter((w) => w.kind === 'both').map((w) => w.len).join(' ') === '18 18', JSON.stringify(X.ways(F).map((w) => [w.kind, w.len])));

    // a key's own sheet, and its name
    await press(ids(T('safes.cfg.look'))[0], 0, 600);
    await shot('n-key', true);
    await press(ids(D).pop(), 0, 300);
    globalThis.__lordKey(107, 1, 'End', '', 'End', 0); globalThis.__lordKey(107, 0, 'End', '', 'End', 0);
    await typeText(' 2');
    await click('safes.cfg.save', null, 600);
    step('it has its new name', shown(`${D} 2`));

    // kept in Passwords, and what that costs
    if (sdk.getApp('passwords')) {
      const toggle = async () => { const id = last(T('safes.cfg.keep')), l = id && box(P.parent.get(P.parent.get(id))); if (!l) return; const rtl = sdk.direction() === 'rtl', x = rtl ? l[0] + 36 : l[0] + l[2] - 36, y = l[1] + l[3] / 2; const hit = [...new Set([...P.parent.keys()])].filter((i) => { const b = box(i); return b && b[2] < 60 && b[2] > 20 && b[3] < 36 && x >= b[0] && x <= b[0] + b[2] && y >= b[1] && y <= b[1] + b[3]; })[0]; await press(hit, 0, 700); };
      await toggle();
      step('it says what it costs', ids(T('safes.cfg.keep.both')).length > 1);
      await type(PW(), 18);
      await shot('n-keep', true);
      await click('safes.cfg.keep.go', null, 900);
      step('kept', (await info()).kept === true);
      await toggle();
      step('and taken out, with nothing asked', (await info()).kept === false);
    }

    // both → either: weaker, and said; one of the keys isn't here
    await press(ids(T('safes.cfg.mode.either'))[0]);
    step('less will be needed: said', [...P.texts.values()].some((x) => String(x).includes(T('safes.cfg.will.weaker'))));
    await click('safes.cfg.continue', null, 600);
    await type(PW(), 18); await click('safes.cfg.next', null, 900);
    await type(REC, 47); await click('safes.cfg.next', null, 700);
    await type(NEW(), 20); await type(T('safes.repeat'), 20); await click('safes.cfg.next', null, 700);
    step('each key is asked for by its name', shown(T('safes.cfg.bring', { key: `${D} 2` })));
    await shot('n-bring', true);
    await click('safes.sk.without', null, 300);
    await click('safes.cfg.next', null, 900);
    await click('safes.cfg.bring.skip', null, 500);
    step('the one that isn\'t here is said by its name before the end', shown(T('safes.cfg.bring.gone', { key: 'Spare key' })));
    await shot('n-skipped', true);
    await type(PW(), 20); await click('safes.cfg.finish', null, 900);
    step('either one opens it', (await kinds()) === 'key password recovery' && shown(`${D} 2`), await kinds());

    // a key that got its PIN later
    set({ id: 'k', kind: 'key', label: 'Key at home', dev: D, pin: false, known: true }, { id: 'p', kind: 'password', len: 14 });
    X.keys[D] = { pin: 0, tries: 8 };
    await reopen();
    step('nothing is said of a key without a PIN', !shown(T('safes.cfg.hasPinWhy')));
    await click('safes.cfg.look', null, 500);
    await click('files.close', null, 300);
    await press(ids(T('safes.cfg.look'))[1], 0, 600);
    await click('safes.cfg.key.askPin', null, 600);
    step('the key has no PIN: said, with how to give it one, and no field for it', shown(T('safes.err.no-pin-set')) && shown(T('safes.sk.set')) && !shown(T('safes.cfg.pin.field')) && !shown(T('safes.sk.without')));
    await click('safes.sk.set', null, 400);
    step('the PIN is the key\'s own: said', shown(T('safes.cfg.keyPin.every')));
    await type(T('safes.cfg.keyPin.new'), 6); await type(T('safes.cfg.keyPin.again'), 6);
    await shot('n-setpin', true);
    await click('safes.sk.save', null, 900);
    step('it has one, and it is asked for', X.keys[D].pin === 6 && shown(T('safes.sk.given')) && shown(T('safes.cfg.pin.field')));
    await click('files.cancel', null, 900);
    step('nothing was left behind', (await kinds()) === 'key password recovery', await kinds());
    await press(ids(T('safes.cfg.look'))[1], 0, 600);
    await click('safes.cfg.keyPin.open', null, 900);
    step('another PIN for the key: the one of now first', shown(T('safes.cfg.keyPin.has')));
    await type(T('safes.cfg.keyPin.old'), 6); await type(T('safes.cfg.keyPin.new'), 7); await type(T('safes.cfg.keyPin.again'), 7);
    await shot('n-keypin', true);
    await click('safes.cfg.password.go', null, 900);
    step('it has another', X.keys[D].pin === 7 && shown(T('safes.cfg.keyPin.ok')));
    await click('files.close', null, 700);
    step('and the window says that this safe doesn\'t ask for it', shown(T('safes.cfg.hasPin', { key: 'Key at home' })));
    await shot('n-notice');
    await click('safes.cfg.key.askPin', null, 600);
    await type(T('safes.cfg.pin.field'), 7);
    await press(await found(T('passwords.method.fido')), 0, 300);                       // confirmed with the same key, with a touch
    await shot('n-pin', true);
    await click('safes.cfg.next', null, 1300);
    await type(T('safes.cfg.pin.field'), 7);
    await click('safes.cfg.pin.go', null, 1000);
    step('the same key, now with its PIN, and only that', (await info()).ways.filter((w) => w.kind === 'key').map((w) => w.pin).join() === 'true' && !shown(T('safes.cfg.hasPin', { key: 'Key at home' })), JSON.stringify((await info()).ways));

    // the recovery key
    await click('safes.cfg.check', null, 600);
    await type(REC, 47); await click('safes.cfg.check.go', null, 800);
    step('the one on paper works', shown(T('safes.cfg.check.ok')));
    await shot('n-check', true);
    await click('files.close', null, 500);
    step('and its day is remembered', !shown(T('safes.cfg.recovery.untried')) && shown(T('safes.cfg.recovery.tried')));
    await click('safes.cfg.recovery.new', null, 600);
    await type(PW(), 14); await click('safes.cfg.next', null, 500);
    await press(await found(T('safes.cfg.recovery.seen')), 0, 300);
    await shot('n-why', true);
    await click('cloud.crypt.create', null, 900);
    await noted();
    step('somebody may have it: everything can go to a new safe', shown(T('safes.cfg.recovery.seenRenew')) && shown(T('safes.cfg.renew.open')));
    await shot('n-seen', true);
    await click('safes.cfg.renew.open', null, 700);
    await press(await found(T('safes.cfg.mode.both')), 0, 300);
    await type(NEW(), 16); await type(T('safes.repeat'), 16); await type(T('safes.cfg.pin.field'), 7);
    await shot('n-renew', true);
    await click('safes.cfg.next', null, 500);
    await type(PW(), 14);
    S.set({ shrinkMs: 400 });
    await click('safes.cfg.renew.go', null, 900);
    await shot('n-renewing', true);
    S.set({ shrinkMs: 10 });
    for (let i = 0; i < 40 && !shown(T('safes.recovery.nobody'), true); i++) await sleep(200);
    await noted();
    step('the new one is there, and the old one stays', shown(T('safes.cfg.renew.keep', { name: 'Papers' })) && there(F));
    await click('files.close', null, 500);

    // when it closes, and its care
    await reopen('closing');
    step('taking the key out can close it', shown(T('safes.closing.key')));
    await shot('n-closing');
    await reopen('care');
    await click('safes.cfg.look.now', null, 600);
    await type(PW(), 14); await click('safes.cfg.look.go', null, 800);
    step('it was looked at', shown(T('safes.cfg.look.ok')));
    await shot('n-look', true);
    await click('files.close', null, 500);
    await shot('n-care');

    // closed in the middle: what was added goes, also when the request was still on its way
    const day = Date.now() - 86400e3 * 20;
    const starts = (k) => T(k, { ways: '\u0001' }).split('\u0001')[0];               // up to the names
    const both = async () => { set({ id: 'k', kind: 'key', label: D, dev: D, pin: false, added: day }); X.keys[D] = { pin: 0, tries: 8 }; await reopen(); };
    // (as far as the new password with the key, asked for and not answered yet)
    const joining = async () => {
      await press(ids(T('safes.cfg.mode.both'))[0]); await click('safes.cfg.continue', null, 600); await click('safes.cfg.next', null, 900);
      await type(REC, 47); await click('safes.cfg.next', null, 700);
      await type(NEW(), 16); await type(T('safes.repeat'), 16); await click('safes.sk.without', null, 300);
    };
    await both();
    await press(ids(T('safes.cfg.mode.both'))[0]); await click('safes.cfg.continue', null, 600);
    const shut = async () => { for (const w of settingsWindows()) sdk.wm.close(w.id, true); await sleep(300); };
    X.deaf = true;
    const undone = sdk.safes.undo, asked = [];
    sdk.safes.undo = (...a) => { asked.push(a[1]); return undone(...a); };
    S.set({ speed: 3 });
    await click('safes.cfg.next', null, 60); await shut(); S.set({ speed: 0.15 });
    await until(() => asked.length > 0 && !X.at, 12000);
    step('the window closed while a change begins, and its answer comes all the same: it doesn\'t stay begun', asked.length === 1 && !X.at && (await kinds()) === 'key recovery', JSON.stringify([asked, X.at]));
    // and while its last step is on its way: it ends well, so nothing is undone nor said
    await both(); await joining(); await click('safes.cfg.next', null, 900);
    asked.length = 0;
    const had = sdk.notifications.get().length;
    await type(PW(), 16);
    S.set({ speed: 3 });
    await click('safes.cfg.finish', null, 60); await shut(); S.set({ speed: 0.15 });
    await until(() => !X.at, 12000); await sleep(800);
    step('closed while the last step was on its way: it is done, and nothing says that it wasn\'t', !X.at && !asked.length && (await kinds()) === 'both recovery' && !sdk.notifications.get().slice(had).some((x) => String(x.body).includes(T('safes.cfg.halfway'))), JSON.stringify([asked, await kinds()]));
    X.deaf = false; sdk.safes.undo = undone;
    await both(); await joining(); await click('safes.cfg.next', null, 900);
    step('added', (await kinds()) === 'both key recovery', await kinds());
    globalThis.SCENE_NO_KEYBOARD = true;
    await sleep(1800);
    await click('files.cancel', null, 1500);
    step('closed from a remote desktop: it can\'t be taken off from there, and what opens it now is said', (await kinds()) === 'both key recovery' && shown(T('safes.cfg.unfinished')) && says(`${starts('safes.cfg.halfway.now')}${D}`) && !says(starts('safes.cfg.halfway.gone')), await kinds());
    await shot('n-halfway-afar');
    globalThis.SCENE_NO_KEYBOARD = false;
    await sleep(3500);
    step('and at this computer again it goes by itself, with what was said', (await kinds()) === 'key recovery' && !shown(T('safes.cfg.unfinished')), await kinds());
    await both(); await joining(); await click('safes.cfg.next', null, 900);
    X.fail('undo', 'failed');
    await click('files.cancel', null, 1300);
    const alone = (key) => `${key} (${sdk.inSentence(T('safes.cfg.key.alone'))})`;
    step('it couldn\'t be taken off: every way that opens it now is named, and which one needs the password too', says(`${starts('safes.cfg.halfway.now')}${alone(D)}`) && !says(T('safes.cfg.halfway.both', { key: D })) && !says(starts('safes.cfg.halfway.gone')));
    step('it is said once, with what finishes it and what undoes it', ids(T('safes.cfg.unfinished')).length === 1 && ids(T('safes.cfg.finish')).length === 1 && ids(T('safes.cfg.undo')).length === 1 && !shown(T('files.close')));
    step('a key in its old way and in its new one is one key, and the one that is plugged in', ids(D).length === 1 && says(T('safes.cfg.key.alone')) && says(T('safes.cfg.key.now')));
    await shot('n-halfway');
    X.set(F, X.ways(F).filter((w) => w.kind !== 'key'));
    sdk.safeMoved(F, `${F}.x`);                                      // it looks where it went, and reads this one again
    await sleep(900);
    step('and what doesn\'t any more, as the list changes', says(`${starts('safes.cfg.halfway.now')}${T('safes.cfg.halfway.both', { key: D })}`) && !says(starts('safes.cfg.halfway.gone')) && !shown(T('safes.cfg.finish')) && ids(T('safes.cfg.unfinished')).length === 1);
    await shot('n-halfway-gone');
    // the window has gone, and what was added couldn't be taken off: a notice says the same
    await both(); await joining(); await click('safes.cfg.next', null, 900);
    X.fail('undo', 'failed');
    const old = sdk.notifications.get().map((n) => n.id);
    await shut();
    const told = () => sdk.notifications.get().filter((n) => !old.includes(n.id)).map((n) => String(n.body).replace(/\u200f/g, ''));
    await until(() => told().length > 0);
    step('with no window it is told in a notice, with what opens it now', told().length === 1 && told()[0].startsWith(T('safes.cfg.halfway')) && told()[0].includes(alone(D)), JSON.stringify(told()));
    win = null;
    await shot('n-halfway-notice');
    for (const n of sdk.notifications.get()) sdk.dismissNotification(n.id);

    // the answer of a change comes when the window is already another safe's (that took the place of this one's file): nothing of it is written there
    {
      await both(); await joining(); await click('safes.cfg.next', null, 900);
      const was = { undo: sdk.safes.undo, info: sdk.safes.info };
      let release = null;
      sdk.safes.undo = () => new Promise((r) => { release = r; });
      await click('files.cancel', null, 500);
      sdk.safes.info = (p) => was.info(p).then((i) => ({ ...i, uuid: '5afe0000-0000-4000-8000-00000000beef', ways: [{ id: 'z', kind: 'key', label: 'Key of the other', added: day }, { id: 'r', kind: 'recovery', label: '', added: day }] }));
      sdk.openSafeSettings(F, 'ways');
      await until(() => shown('Key of the other'));
      const here = settingsWindows().length, n0 = sdk.notifications.get().map((n) => n.id);
      release?.({ ways: [{ id: 'k', kind: 'key', label: 'Key of before', added: day }, { id: 'r', kind: 'recovery', label: '', added: day }], left: '', back: true });
      await sleep(700);
      step('a late answer isn\'t written in another safe\'s window', !!release && here === 1 && shown('Key of the other') && !shown('Key of before') && !shown(T('safes.cfg.recovery.undone')));
      step('and what it had to say goes to a notice', sdk.notifications.get().some((n) => !n0.includes(n.id) && String(n.body).replace(/\u200f/g, '') === T('safes.cfg.recovery.undone')));
      Object.assign(sdk.safes, was);
      for (const n of sdk.notifications.get()) sdk.dismissNotification(n.id);
    }

    // two keys that are called the same, of before each had a name of its own: told apart wherever they are named
    const early = new Date(2026, 11, 9, 10, 5).getTime();
    set({ id: 'k1', kind: 'key', label: D, dev: 'x', pin: false, added: early }, { id: 'k2', kind: 'key', label: D, dev: D, pin: false, added: early + 86400000 });
    await reopen();
    const dated = (ms) => `${D} (${sdk.formatDate(new Date(ms), 'numeric')})`.replace(/\u200f/g, '');
    step('two of one name are told apart by their day, and which one is plugged in is said', shown(dated(early)) && shown(dated(early + 86400000)) && !shown(D) && says(T('safes.cfg.key.now')));
    await shot('n-twins');

    // a change that was cut
    set({ id: 'k', kind: 'key', label: D, dev: D, pin: false }, { id: 'b', kind: 'both', label: D, dev: D, len: 16, pin: false });
    X.keys[D] = { pin: 0, tries: 8 };
    X.cut[F] = ['b'];
    await reopen();
    step('a change that wasn\'t finished is said', shown(T('safes.cfg.unfinished')));
    await shot('n-unfinished');
    await click('safes.cfg.undo', null, 600);
    await click('safes.cfg.undo', null, 1100);
    step('undone, it opens as before', (await kinds()) === 'key recovery', await kinds());
    // the time went by
    X.until = 900;
    await press(ids(T('safes.cfg.mode.either'))[0]);
    await click('safes.cfg.continue', null, 600);
    await click('safes.cfg.next', null, 1900);
    step('its last minute is said', await until(() => shown(T('safes.cfg.soon')), 4000), JSON.stringify([...P.texts.values()].slice(-14)));
    await type(NEW(), 12); await type(T('safes.repeat'), 12);
    await click('safes.cfg.next', null, 800);
    step('it ended: said, and nothing is left on the screen', shown(T('safes.err.change-gone')) && !shown(T('safes.cfg.soon')));
    X.until = 300000;

    // said by lord-server: it asked for both before, or a way was changed by another program
    reset({});
    X.mark(F, { neededBoth: true });
    X.set(F, [{ id: 'p', kind: 'password', len: 14 }, { id: 'b', kind: 'both', label: 'Key at home', dev: D, len: 14, pin: false, unverified: true }, { id: 'r', kind: 'recovery' }]);
    await reopen();
    step('less is needed than before: said', shown(T('safes.cfg.lessNow')) && shown(T('safes.cfg.lessNow.go')));
    step('a way LordOS didn\'t make as it is isn\'t counted as both', shown(T('safes.cfg.doubt', { key: 'Key at home' })) && shown(T('safes.cfg.mode.password.line')));
    await shot('n-doubt');
    set({ id: 'k', kind: 'key', label: D, dev: D, pin: false });
    await reopen();

    // a new one that needs both
    sdk.askSafe('new');
    await sleep(900);
    const w = win; win = null;
    await click('passwords.method.fido', null, 400);
    await click('safes.new.both', null, 400);
    step('a new safe can need both', shown(T('safes.cfg.mode.both.what')));
    await shot('n-new', true);
    await click('files.cancel', null, 500);
    win = w;

    // refused: from a remote desktop, and to an agent
    const ask = { begin: () => sdk.safes.begin(F, { goal: 'both', proof: 'key' }, {}), step: () => sdk.safes.step(F, { change: 'c', kind: 'key' }, {}), finish: () => sdk.safes.finish(F, { change: 'c', proof: 'key' }, {}), rename: () => sdk.safes.rename(F, 'k', 'x'),
      tryWay: () => sdk.safes.tryWay(F, { way: 'key' }, {}), keep: () => sdk.safes.keep(F, { way: 'password' }, {}), forget: () => sdk.safes.forget(F), keyPin: () => sdk.safes.keyPin({}), renew: () => sdk.safes.renew(F, { way: 'key', to: `${H}/x.safe`, key: true }, {}) };
    globalThis.SCENE_NO_KEYBOARD = true;
    await sleep(1800);
    await shot('n-afar');
    for (const c of Object.keys(ask)) step(`${c} is refused from there`, ['afar', 'false'].includes(await why(ask[c]())));
    globalThis.SCENE_NO_KEYBOARD = false;
    if (lord.hands) {
      const was = lord.hands.injecting;
      lord.hands.injecting = () => true;
      for (const c of [...Object.keys(ask), 'check', 'undo', 'keyState']) step(`${c} is refused to an agent`, ['refused', 'false'].includes(await why((ask[c] || { check: () => sdk.safes.check(F, { way: 'key' }, {}), undo: () => sdk.safes.undo(F, 'c'), keyState: () => sdk.safes.keyState() }[c])())));
      lord.hands.injecting = was;
    }
    step('nothing of that was made', (await kinds()) === 'key recovery' && !there(`${H}/x.safe`), await kinds());
  };

  // ---- what a sheet says of the security key that is plugged in, in each of its states: a new safe, and opening one ----
  const keys = async () => {
    const X = S.next, D = 'YubiKey 5C NFC', PIN = () => T('safes.cfg.pin.field'), MAYBE = () => T('passwords.fido.pinOptional');
    const set = (pin) => { reset({}); X.set(F, [{ id: 'k', kind: 'key', label: D, dev: D, pin }, { id: 'r', kind: 'recovery' }]); };
    const plug = async (v) => { X.plugged = v; await sleep(500); };
    X.keys = { [D]: { pin: 6, tries: 8 }, 'Spare key': { pin: 0, tries: 8 } };
    X.plugged = null;
    set(true);
    const from = X.asks;
    sdk.askSafe('new');
    await sleep(900);
    step('nothing is asked of a key before one is wanted', X.asks === from);
    await click('passwords.method.password', null, 300); await click('passwords.method.fido', null, 600);
    step('no key: to plug it in, and no field', shown(T('safes.sk.insert')) && !shown(PIN()) && !shown(MAYBE()));
    await shot('k1-none', true);
    await click('cloud.crypt.create', null, 500);
    step('and it doesn\'t go on', shown(T('safes.sk.insert')) && !shown(T('safes.new.making')));
    await plug(D);
    step('a key with a PIN: the field, and what it is', shown(T('safes.sk.here')) && shown(D) && shown(PIN()) && shown(T('safes.sk.pinWhy')));
    await click('cloud.crypt.create', null, 500);
    step('and it waits for it', shown(PIN()) && !shown(T('safes.new.making')));
    await shot('k2-pin', true);
    await plug('Spare key');
    step('a key without one: said, with both ways to go on', shown(T('safes.sk.bare')) && shown(T('safes.sk.bareWhy')) && shown(T('safes.sk.set')) && shown(T('safes.sk.without')) && !shown(PIN()));
    await shot('k3-bare', true);
    await click('safes.sk.without', null, 400);
    step('without it: said', shown(T('safes.sk.withoutOn')));
    await shot('k3-without', true);
    await click('safes.sk.set', null, 400);
    await type(T('safes.cfg.keyPin.new'), 3); await type(T('safes.cfg.keyPin.again'), 3); await click('safes.sk.save', null, 500);
    step('too short for that key: said', shown(T('safes.err.pin-short')));
    await more(3, 3); await sleep(100);
    await shot('k3-set', true);
    await plug([D, 'Spare key']);
    step('two of them: the field, for the one that has it', shown(MAYBE()) && !shown(PIN()));
    await shot('k-many', true);
    const asked = X.asks;
    await sleep(2500);
    step('and it isn\'t asked by the clock', X.asks === asked && asked - from === 4, String(asked - from));
    X.fail('keyState', 'failed');
    await plug(D);
    step('one that can\'t be read: as when there are two', shown(MAYBE()));
    await click('files.cancel', null, 500);

    const open = async () => { sdk.askSafe('open', F); await sleep(900); };
    X.plugged = null;
    await open();
    step('opening, with no key: to plug it in', shown(T('safes.sk.insert')) && !shown(PIN()) && !shown(MAYBE()));
    await shot('k5-none', true);
    await plug(D);
    step('this way needs its PIN', shown(PIN()));
    await shot('k5-pin', true);
    await type(PIN(), 5); await click('files.menu.open', null, 800);
    step('a wrong one: how many tries are left', shown(`${T('safes.err.pin')} ${T('safes.pinLeft', { count: 7 })}`));
    await shot('k4-wrong', true);
    X.keys[D].tries = 4;
    await type(PIN(), 5); await click('files.menu.open', null, 800);
    step('few: and what happens after them', shown(`${T('safes.err.pin')} ${T('safes.pinLeft', { count: 3 })} ${T('safes.pinFew')}`));
    await shot('k4-few', true);
    X.replug = true;
    await type(PIN(), 5); await click('files.menu.open', null, 800);
    step('three in a row: to take it out and plug it in again, and no number', shown(T('safes.err.pin-replug')));
    await shot('k4-replug', true);
    X.replug = false;
    await click('files.cancel', null, 500);
    set(false);
    await open();
    step('a way that was added without it: only the touch', shown(T('safes.sk.touch')) && !shown(PIN()) && !shown(MAYBE()));
    await shot('k5-touch', true);
    await click('files.menu.open', null, 900);
    step('and it opens', sdk.safes.mountOf(F) !== '');

    // the key that opened it is taken out
    const G = `${H}/Documents/Photos.safe`, isOpen = (p) => sdk.safes.mountOf(p) !== '', K = (n, o) => T(`safes.keyout.${n}`, o), said = (x) => [...P.texts.values()].some((y) => String(y).includes(x));
    const again = async () => { if (!isOpen(F)) { await sdk.safes.open(F, { way: 'key' }, {}); await sleep(200); } };
    const rule = async (p = F) => (await sdk.safes.info(p)).closing.key;
    const clean = () => { for (const n of sdk.notifications.get()) sdk.dismissNotification(n.id); };
    step('at first it asks', (await rule()) === 'ask');
    X.keyOut([F]);
    await sleep(900);
    step('taken out: it asks, and says how long it waits', shown(K('title')) && said(K('which', { name: 'Papers' })));
    await shot('o1-ask');
    X.keyBack();
    await sleep(300);
    step('put back: the notice goes and nothing is done', !shown(K('title')) && isOpen(F));
    X.keyOut([F]);
    await sleep(400);
    await press(await found(K('title')), 0, 300);
    step('a click on the notice itself answers nothing', shown(K('title')) && isOpen(F));
    await press(await found(K('stay')), 0, 400);
    step('left open: only this time', !shown(K('title')) && isOpen(F) && (await rule()) === 'ask');
    X.keyOut([F], 1500);
    await sleep(2300);
    step('nobody answers: it closes', !shown(K('title')) && !isOpen(F));
    await again();
    S.set({ busy: { [F]: [{ app: 'Text Editor' }] } });
    X.keyOut([F], 1200);
    await sleep(2000);
    step('with a file open it stays, and which app has it is said', isOpen(F) && shown(T('safes.left.title', { name: 'Papers' })) && said(T('safes.left.body', { app: 'Text Editor' })));
    await shot('o2-busy');
    clean();
    X.keyOut([F]);
    await sleep(400);
    await press(await found(K('close')), 0, 900);
    step('closed by hand: the same', isOpen(F) && shown(T('safes.left.title', { name: 'Papers' })) && !shown(K('title')));
    clean();
    S.set({ busy: {} });
    // two with the same key
    lord.fs.write(G, lord.fs.read(F, 'text').split('\n')[0] + '\n');               // (its file, that isn't Papers: it gets a number of its own)
    S.add(G, { size: 100 * GB, used: 7.1 * GB, at: Date.now() });
    X.set(G, [{ id: 'k', kind: 'key', label: D, dev: D, pin: false }, { id: 'r', kind: 'recovery' }]);
    await sdk.safes.open(G, { way: 'key' }, {});
    X.keyOut([F, G]);
    await sleep(500);
    step('two of them: one notice, with how many', said(K('whichMany', { count: 2 })) && ids(K('title')).length === 1);
    await press(await found(K('alwaysMany')), 0, 300);
    await shot('o3-two');
    // refused: to an agent, and away from this computer
    if (lord.hands) {
      const was = lord.hands.injecting;
      lord.hands.injecting = () => true;
      await press(await found(K('closeMany')), 0, 400);
      step('an agent doesn\'t answer it', isOpen(F) && isOpen(G) && shown(K('title')));
      step('nor keeps it open', sdk.safes.keepOpen(F) === false);
      lord.hands.injecting = was;
    }
    globalThis.SCENE_NO_KEYBOARD = true;
    await sleep(1800);
    step('from a remote desktop: said, with nothing to press', said(K('afar')) && !shown(K('closeMany')) && sdk.safes.keepOpen(F) === false);
    globalThis.SCENE_NO_KEYBOARD = false;
    await sleep(1800);
    await press(await found(K('closeMany')), 0, 900);
    step('closed, and kept for the next times', !isOpen(F) && !isOpen(G) && (await rule()) === 'close' && (await rule(G)) === 'close');
    await again();
    X.keyOut([F]);
    await sleep(500);
    step('then it closes with nothing asked', !isOpen(F) && !shown(K('title')));
    // Do Not Disturb doesn't hide a question
    await sdk.safes.setClosing(F, { sleep: true, lock: false, idle: 0, key: 'ask' });
    await again();
    sdk.settings.set((s) => ({ ...s, notifications: { ...(s.notifications || {}), dnd: true } }));
    X.keyOut([F]);
    await sleep(500);
    step('shown under Do Not Disturb too, and in no history', shown(K('title')) && !sdk.notifyHistory.get().some((n) => n.title === K('title')));
    X.keyBack();
    sdk.settings.set((s) => ({ ...s, notifications: { ...(s.notifications || {}), dnd: false } }));
    // the setting
    await reopen('closing');
    step('its setting, with the three', shown(T('safes.closing.key')) && shown(T('safes.closing.key_ask')));
    await shot('o4-setting');
    await press(await found(T('safes.closing.key_ask')), 0, 500);
    await shot('o5-choices');
    await press(await found(T('safes.closing.key_stay')), 0, 400);
    await click('safes.cfg.save', null, 500);
    step('saved', (await rule()) === 'stay');
  };

  (async () => {
    await sleep(2500);
    step('the stand-in is in this build', !!S && sdk.safesAvailable());
    if (!S) { log('done'); return; }
    S.set({ speed: 0.15, touchMs: 10 });
    reset({ key: 'YubiKey 5C NFC' });
    sdk.settings.set({ safes: { known: [F] } });
    if (there(`${H}/.scene-keys`)) { await keys(); log('done'); return; }
    if (S.next) { await next(); log('done'); return; }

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
      await press(await found(T('safes.menu.settings'), true), 0, 900);
      step('it opens the window', settingsWindows().length === 1);
    }
    // the i: the "i" by itself, at the start of the status bar
    sdk.wm.focus(files.id);
    await sleep(300);
    if (!OWN_SIDE) await press(last('i', true), 0, 900);
    step('the i of the status bar opens the same one (not in a theme with its own Files)', OWN_SIDE || settingsWindows().length === 1);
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

    // the same one again
    await click('safes.new.change', null, 700);
    await type(T('passwords.method.password'), 17); await type(T('safes.cfg.password.new'), 17); await type(T('safes.repeat'), 17);
    await click('safes.cfg.next', null, 900);
    step('the same password: said, and nothing is asked of the safe', shown(T('safes.cfg.password.same')) && (await info()).ways.filter((w) => w.kind === 'password').length === 1);
    await shot('password-same', true);
    await click('files.cancel', null, 500);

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

    // left in the middle, with a way of before gone already
    reset({ key: 'YubiKey 5C NFC', length: 17 });
    await reopen();
    await press(ids(T('safes.cfg.mode.key'))[0]);
    await click('safes.cfg.continue', null, 600);
    await click('files.cancel', null, 400);
    step('nothing had been done: nothing is said', !shown(T('safes.cfg.halfway')) && (await kinds()) === 'key password recovery');
    reset({ length: 17 });
    await reopen();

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
    await click('safes.cfg.recovery.new', null, 600);
    await type(T('passwords.method.password'), 14);
    await click('safes.cfg.next', null, 500);
    step('it asks why', shown(T('safes.cfg.recovery.why')) && shown(T('safes.cfg.recovery.seenWhatAlone')));
    await press(await found(T('safes.cfg.recovery.seen')), 0, 300);
    await shot('recovery-why', true);
    await click('cloud.crypt.create', null, 900);
    step('the new recovery key is shown', shown(T('safes.recovery.nobody')));
    await shot('recovery', true);
    await noted();
    step('written down, it goes', !shown(T('safes.recovery.nobody')));
    step('somebody may have the old one: what else to do is said, with no button for what can\'t be done', shown(T('safes.cfg.recovery.seenAlone')) && !shown(T('safes.cfg.renew.open')));
    await shot('recovery-seen', true);
    await click('files.close', null, 400);
    for (const c of ['safes.cfg.check', 'safes.closing.key', 'safes.cfg.keep']) step(`${c} isn't there without its call`, !shown(T(c)));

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
    await press(ids('Papers').pop(), 0, 300); await typeText('9'); await sleep(200);
    step('and can\'t be typed: a safe that is open keeps its name', !shown('Papers9') && !shown(T('safes.cfg.file.rename')) && there(F));
    await shot('file-open');
    await click('safes.cfg.closeNow', null, 900);
    step('Close It Now closes it', shown(T('safes.state.closed')) && !shown(T('safes.cfg.file.openWhy')));
    await press(ids('Papers').pop(), 0, 300);
    globalThis.__lordKey(107, 1, 'End', '', 'End', 0); globalThis.__lordKey(107, 0, 'End', '', 'End', 0);
    await typeText('2');
    await sleep(300);
    await shot('file-closed');
    await click('safes.cfg.file.rename', null, 900);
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
    await press(await found(T('shell.picker.chooseFolder')), 0, 900);
    step('a file with that name there is not touched', shown(T('safes.err.exists')) && lord.fs.read(`${H}/Documents/2026/Papers2.safe`, 'text') === 'another one' && there(`${H}/Documents/Papers2.safe`));
    lord.fs.rename(`${H}/Documents/2026/Papers2.safe`, `${H}/Documents/2026/other.txt`);
    await click('safes.cfg.file.move', null, 1200);
    await press(last('2026'), 0, 500);
    await press(await found(T('shell.picker.chooseFolder')), 0, 1500);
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
    // several places, as Backups answers with jobs: "it isn't there" only where every one was read
    const old = { ...lord.backup }, err = (code) => Object.assign(new Error(code), { code });
    const dest = (id, more) => ({ id, state: 'idle', why: '', available: true, checking: false, damaged: [], others: 0, newer: 0, unread: 0, ...more });
    const places = async (dests, sets, ls) => {
      Object.assign(lord.backup, { status: () => ({ state: 'idle', dest: '', checking: false, destAvailable: true, reads: 1, rev: 1, keySets: sets, jobs: [{ id: '00000000', dests }] }),
        config: () => ({ rev: 1, jobs: [{ id: '00000000', name: '', sources: [''], exclude: [], dests: dests.map((d) => ({ id: d.id, include: null })) }] }), list: () => globalThis.__sceneBackup.snaps, ls });
      sdk.backupStatus.set(null); sdk.backupStatus.set(lord.backup.status());
      await reopen('care');
    };
    await places([dest('a'), dest('b', { keys: 's1' })], [{ id: 's1', open: 0 }], () => []);
    step('a place with its keys locked: it isn\'t known', shown(T('safes.cfg.copies.unknown')) && shown(T('safes.cfg.copies.lockedWhy')) && !shown(T('safes.cfg.copies.never')));
    await shot('care-locked');
    await places([dest('a'), dest('b')], [], (id, dir, at) => { if (at.dest === 'b') throw err('backup.readFailed'); return []; });
    step('one that can\'t be read: neither', shown(T('safes.cfg.copies.unknown')) && shown(T('safes.cfg.copies.unknownWhy')) && !shown(T('safes.cfg.copies.never')));
    await shot('care-unknown');
    await places([dest('a'), dest('b')], [], () => []);
    step('every one was read, and it isn\'t in them', shown(T('safes.cfg.copies.never')));
    await places([dest('a'), dest('b', { keys: 's1' })], [{ id: 's1', open: 1 }], (id, dir, at) => (at.dest === 'b' ? [{ name: 'Papers.safe', dir: false }] : []));
    step('it is in the second one', shown(T('safes.cfg.copies.copied')));
    Object.assign(lord.backup, old); sdk.backupStatus.set(null); sdk.backupStatus.set(lord.backup.status());

    // ---- its file isn't there any more, or another safe is ----
    await reopen();
    lord.fs.rename(F, `${H}/Documents/2026/Away.safe`);
    sdk.safeMoved(F, `${H}/Documents/2026/Nowhere.safe`);
    await sleep(900);
    step('what was read last stays, and says why it can\'t be read', shown('YubiKey 5C NFC') && shown(T('safes.err.missing')) && shown(T('safes.cfg.lastKnown')));
    await press(await found(T('safes.cfg.mode.either')), 0, 300);
    if (last(T('safes.cfg.continue'))) await click('safes.cfg.continue', null, 500);
    step('and nothing is begun', !shown(T('safes.cfg.password.new')));
    await shot('gone');
    await sdk.safes.info(`${H}/Documents/Keys.safe`);                // (read once, so that its file has the number the stand-in gives it)
    lord.fs.rename(`${H}/Documents/Keys.safe`, F);
    await click('remotedesk.tryAgain', null, 700);
    step('another safe with its name isn\'t it', shown(T('safes.cfg.lastKnown')) && shown('YubiKey 5C NFC'));
    lord.fs.rename(F, `${H}/Documents/Keys.safe`);
    lord.fs.rename(`${H}/Documents/2026/Away.safe`, F);
    await click('remotedesk.tryAgain', null, 700);
    step('back in its place, it is read', !shown(T('safes.cfg.lastKnown')) && shown('YubiKey 5C NFC'));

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
