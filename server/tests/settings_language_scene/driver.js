// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_language_scene (0.8.9.6.4): Settings →
// Language & Region → Preferred languages, after five requests in three days for languages LordOS already ships. The
// header says how many languages LordOS is in (counted from the list), the rows say Primary, Second, Third, and the bar
// under them has buttons with names: Add language…, Remove, Use as primary, Move up, Move down; the card under it has
// "See all N languages" and "Ask for a language". The scene reads them the way an agent does (Hands' tree), adds French
// through the pop-up, moves it down, makes it primary with Use as primary and removes it, opens the whole list, asks
// for a language (the address is only recorded, tests/settings_language_scene/pre.js) and makes the page narrow: the
// bar wraps and nothing leaves it. The region is set first, so no region is generated or changed by a new primary
// language; everything is kept in the scene's private home. Run it in es, en and ar (fr and de for the widths).
// Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = id ? lord.getLayout(id) : null; return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const textId = (label) => textIds(label)[0] || null;
  const up = (id, n) => { let x = id; for (let i = 0; i < n && x; i++) x = P.parent.get(x); return x; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = async (id, ms = 700) => { const b = box(id); if (!b) return false; const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); await sleep(ms); return true; };
  const t = (k, v) => sdk.t(`settings.lang.${k}`, v);
  const r = Math.round;
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(600);
    const id = await sdk.media.screenshot('screenshots');
    const res = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${res && res.ok !== false ? 'saved' : 'failed'}`);
  };
  const type = async (s) => { for (const ch of s) { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); await sleep(25); } await sleep(700); };
  const escape = async () => { globalThis.__lordKey(1, 1, 'Escape', '', '', 0); globalThis.__lordKey(1, 0, 'Escape', '', '', 0); await sleep(600); };
  const win = () => (sdk.windows.get() || []).find((x) => x.app === 'settings');
  const prefs = () => sdk.preferredLanguages();
  // what an agent reads of the window: `button "Remove" [ref_7] {disabled} …`
  const reads = () => { try { return String(JSON.parse(globalThis.__lordHands('read', JSON.stringify({ window: win().id }))).text || ''); } catch (e) { return `failed: ${e.message}`; } };
  const line = (role, name) => reads().split('\n').find((l) => l.trim().startsWith(`${role} "${name}"`)) || '';
  const named = (role, name) => !!line(role, name);
  const off = (role, name) => /\{[^}]*disabled/.test(line(role, name));
  // the bar's buttons: the node that takes the click (the text's parent; an arrow is its glyph)
  const btn = (key) => { const id = textId(key === 'up' ? '↑' : key === 'down' ? '↓' : t(key)); return id ? up(id, 1) : null; };
  const bar = () => { const a = btn('addButton'); return a ? up(a, 3) : null; };          // the button → its anchor → the group → the bar
  const nameOf = (id) => sdk.languages().find((l) => l.id === id).name;
  const rowOf = (id) => { const x = textIds(nameOf(id)).find((y) => { const b = box(up(y, 1)); return b && b[3] >= 40 && b[3] <= 44; }); return x ? up(x, 1) : null; };
  const places = () => prefs().map((id, i) => { const row = rowOf(id); if (!row) return '?'; const want = i === 0 ? t('primary') : i === 1 ? t('second') : i === 2 ? t('third') : '';
    const kids = [...(P.kids.get(row) || [])].map((k) => [...(P.kids.get(k) || [])].map((raw) => P.texts.get(raw)).join('')); return want ? (kids.includes(want) ? want : '?') : (kids.length === 2 ? '' : '?'); });
  (async () => {
    await sleep(2500);
    const start = sdk.locale.get().lang;
    // the language added: French (German when LordOS is in French); `other` is one the search must leave out
    const add = start === 'fr' ? { id: 'de', name: 'Deutsch', en: 'German', q: 'deut' } : { id: 'fr', name: 'Français', en: 'French', q: 'fran' };
    add.other = start === 'it' ? 'Nederlands' : 'Italiano';
    // a region of its own first: a new primary language then changes no region (index.jsx primaryChanged)
    sdk.settings.set({ region: 'en_US' });
    sdk.wm.open('settings', { args: { section: 'language' } });
    await sleep(2500);
    const w0 = win();
    if (w0) { sdk.wm.resize(w0.id, 1040, 780); sdk.wm.center(w0.id); }
    await sleep(1500);
    const all = sdk.languages();
    const count = all.filter((l) => !l.user && !l.partial).length;
    log(`languages: ${all.length} in the list, ${count} shipped in full; the list starts as ${prefs().join(', ')}`);
    step('the header: Preferred languages, and how many languages LordOS is in', !!textId(t('preferred')) && !!textId(t('count', { count })) && count >= 30, t('count', { count }));
    { const a = box(textId(t('preferred'))), b = box(textId(t('count', { count }))); const rtl = sdk.direction() === 'rtl';
      step('the count is at the end of the header', !!a && !!b && Math.abs(a[1] + a[3] / 2 - (b[1] + b[3] / 2)) < 6 && (rtl ? b[0] < a[0] + a[2] / 2 : b[0] + b[2] > a[0] + a[2] / 2)); }
    step('the rows say Primary, Second, Third and nothing after', places().join('|') === [t('primary'), t('second'), t('third'), ''].slice(0, prefs().length).join('|'), places().join(' | '));
    step('an agent reads the buttons by name: Add language…, Remove, Use as primary, Move up, Move down',
      named('button', t('addButton')) && named('button', t('removeButton')) && named('button', t('makePrimary')) && named('button', sdk.t('settings.lang.up')) && named('button', sdk.t('settings.lang.down')),
      reads().split('\n').filter((l) => /^\s*(button|link|clickable) /.test(l)).slice(-12).map((l) => l.trim().slice(0, 46)).join(' ; '));
    step('and the links: See all N languages, Ask for a language', named('link', t('missing.all', { count })) && named('link', t('missing.ask')));
    step('the primary language selected: Use as primary and Move up are off, Remove and Move down on',
      off('button', t('makePrimary')) && off('button', sdk.t('settings.lang.up')) && !off('button', t('removeButton')) && !off('button', sdk.t('settings.lang.down')));
    step('the card: Isn’t your language here?, its text', !!textId(t('missing.title')) && !!textId(t('missing.text')));
    step('the helper text under the list stays', !!textId(t('preferredHint')));
    await shot('page');

    // ---- Add language… → the pop-up, the search field focused → French (German when LordOS is in French) ----
    await click(btn('addButton'));
    step('Add language… opens the pop-up: its title, Ready to use', !!textId(t('add')) && !!textId(t('ready')));
    await type(add.q);
    const fr = textIds(add.name).map((id) => up(id, 1)).find((id) => { const b = box(id); return b && b[3] <= 30; });
    step(`the search field has the keys: only ${add.en} is left`, !!fr && !textId(add.other));
    await shot('add-popup');
    await click(fr, 3000);
    step(`${add.en} is added as the first: LordOS is in ${add.en}`, prefs()[0] === add.id && sdk.locale.get().lang === add.id && !!textId(sdk.t('settings.lang.preferred')), prefs().join(', '));
    step('the pop-up closed', !textId(t('ready')));
    step(`${add.en} says Primary, the one before it Second`, places().slice(0, 2).join('|') === `${t('primary')}|${t('second')}`, places().join(' | '));
    await shot('added');

    // ---- Move down, then Use as primary ----
    await click(btn('down'), 3000);
    step(`Move down: ${add.en} is the second, LordOS is back in its language`, prefs()[1] === add.id && sdk.locale.get().lang === start, prefs().join(', '));
    await click(rowOf(add.id));
    step(`${add.en} selected: Use as primary and Move up are on`, !off('button', t('makePrimary')) && !off('button', sdk.t('settings.lang.up')) && named('button', t('makePrimary')));
    await click(btn('makePrimary'), 3000);
    step(`Use as primary: ${add.en} is the first again`, prefs()[0] === add.id && sdk.locale.get().lang === add.id, prefs().join(', '));
    step('and Use as primary is off for it', off('button', t('makePrimary')));

    // ---- Remove ----
    const before = prefs().length;
    await click(btn('removeButton'), 3000);
    step(`Remove: ${add.en} left the list, LordOS is back in its language`, !prefs().includes(add.id) && prefs().length === before - 1 && sdk.locale.get().lang === start, prefs().join(', '));
    step('the region was never touched', sdk.settings.get().region === 'en_US');

    // ---- the card: the whole list, and asking for a language ----
    await click(up(textId(t('missing.all', { count })), 1));
    step('See all N languages opens the whole list: its title is the count', textIds(t('count', { count })).length >= 2 && !!textId(t('ready')));
    await type('portug');
    step('the search field has the keys; a language of the list is shown as already in it', !!textId('Português') && !!textId(t('inList')) && !textId(add.other));
    await shot('all-languages');
    await escape();
    step('the first Escape clears the search and keeps the pop-up (0.8.10, sdk/langpicker.jsx)', !!textId(t('ready')) && !!textId(add.other));
    await escape();
    step('the second Escape closes it', !textId(t('ready')));
    await click(up(textId(t('missing.ask')), 1));
    { const u = P.uris[P.uris.length - 1];
      if (u) step('Ask for a language opens the site\'s language page in the default browser', u[1] === 'https://lordos.org/language/#lg-r' && P.uris.length === 1, `${u[0]} ${u[1]}`);
      else step('Ask for a language: no browser in this session, the page says so with the address', !!textId(t('missing.noBrowser'))); }

    // ---- the window narrower (Settings' page is at most 680 px wide): the bar wraps, nothing leaves it ----
    const header = () => up(textId(t('preferred')), 1);
    for (const want of [1000, 900, 800, 760, 730, 700, 620, 540]) {
      const w = win();
      sdk.wm.resize(w.id, want, w.h);
      sdk.wm.center(w.id);
      await sleep(1500);
      const h = box(header()), b = box(bar());
      if (!h || !b) { step(`window ${want}: the bar`, false); continue; }
      const bs = ['addButton', 'removeButton', 'makePrimary', 'up', 'down'].map((k) => box(btn(k)));
      const inside = bs.every((x) => x && x[0] >= b[0] - 0.6 && x[0] + x[2] <= b[0] + b[2] + 0.6 && x[1] >= b[1] - 0.6 && x[1] + x[3] <= b[1] + b[3] + 0.6);
      const apart = bs.every((x, i) => bs.every((y, j) => i >= j || !x || !y || x[0] + x[2] <= y[0] + 0.6 || y[0] + y[2] <= x[0] + 0.6 || x[1] + x[3] <= y[1] + 0.6 || y[1] + y[3] <= x[1] + 0.6));
      const whole = ['addButton', 'removeButton', 'makePrimary'].every((k) => { const tx = box(textId(t(k))), bx = box(btn(k)); return tx && bx && tx[0] >= bx[0] - 0.6 && tx[0] + tx[2] <= bx[0] + bx[2] + 0.6; });
      const ww = win();
      log(`window ${ww.w} px: the page ${r(h[2])} wide, the bar ${r(b[2])} wide and ${r(b[3])} high (${b[3] > 50 ? 'wrapped' : 'one line'}); buttons at ${bs.map((x) => (x ? `${r(x[0] - b[0])}+${r(x[2])}` : '?')).join(' ')}`);
      step(`window ${want}: every button is inside the bar`, inside);
      step(`window ${want}: no button over another`, apart);
      step(`window ${want}: every label whole inside its button`, whole);
      step(`window ${want}: the bar is inside the window`, b[0] >= ww.x - 0.6 && b[0] + b[2] <= ww.x + ww.w + 0.6);
      if (want === 700 || want === 540) await shot(`window-${want}`);
    }
    log('done');
  })().catch((e) => { log(`driver failed missing (${e && e.message})`); log('done'); });
})();
