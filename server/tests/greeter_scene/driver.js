// driver.js — goes after the theme bundle in tests/app_scene_headless.sh greeter_scene (0.8.9.6.4): the login and lock
// screen over a made-up lord-sessiond (pre.js), at any size:
//   SCENE_SIZE=1366x768 tests/app_scene_headless.sh greeter_scene OUT greeter en
// (the 4th argument is the language the screen has saved from an older version; GREETER_LANG the computer's, default
// pt_BR.UTF-8). It checks GitHub #341 (the saved English gives way to the computer's Portuguese, a later change is
// followed, a pick from the menu stays, picking the computer's own language follows it again) and #337 (the language
// list fits the display and scrolls: the wheel, Home, End, Page Up/Down, the arrows, typing a name, Enter, Esc; it
// opens with the checked language in sight; in Arabic its rows are mirrored), and the keyboard layout list. Lines
// start with "APP-SCENE"; nothing is signed in, and no request other than hello may leave.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  // the newest shown node with that text (a language change mounts the screen again)
  const textId = (label) => { let out = null; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out = id; } return out; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = async (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); await sleep(700); };
  const key = async (name, chr = '') => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await sleep(350); };
  const W = lord.screen.width, H = lord.screen.height;
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(700);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const langs = () => sdk.languages().filter((l) => !l.user);
  const nameOf = (id) => (langs().find((l) => l.id === id) || {}).name || id;
  // the open list: its rows by language, the view that scrolls (the row's text → row → content → view) and the panel
  const list = () => {
    const rows = langs().map((l) => ({ id: l.id, name: l.name, text: textId(l.name) })).filter((r) => r.text && P.parent.get(r.text));
    // the button shows the current language's name too: a row's text hangs from a row inside the view
    const inList = rows.map((r) => {
      let best = null;
      for (const [raw, s] of P.texts) {
        if (s !== r.name) continue;
        const t = P.parent.get(raw), row = t && P.parent.get(t), content = row && P.parent.get(row), view = content && P.parent.get(content);
        // (0.8.10) the view hangs from the language list (sdk/langpicker.jsx: the search field, then the view), the list from the panel
        if (t && row && view && box(row) && box(row)[3] === 30 && box(view)) best = { ...r, text: t, row, content, view, panel: P.parent.get(P.parent.get(view)) };
      }
      return best;
    }).filter(Boolean);
    if (!inList.length) return null;
    return { rows: inList, view: inList[0].view, panel: inList[0].panel };
  };
  const inView = (l, id) => { const r = l.rows.find((x) => x.id === id); if (!r) return false; const b = box(r.row), v = box(l.view); return !!b && !!v && b[1] >= v[1] - 0.6 && b[1] + b[3] <= v[1] + v[3] + 0.6; };
  const openLang = async () => { const pill = textId(nameOf(sdk.locale.get().lang)); if (pill) await click(pill); await sleep(500); return list(); };
  const wheel = async (l, notches) => { const v = box(l.view); for (let i = 0; i < 12; i++) { ev('wheel', l.rows[0].row, v[0] + 20, v[1] + 20, notches); await sleep(40); } await sleep(400); };

  (async () => {
    await sleep(3500);
    step('the made-up lord-sessiond is in place', P.fake === true && P.hellos >= 1, `${P.hellos} hellos`);
    const sysLang = sdk.languageOfLocale(P.lang, langs().map((l) => l.id)) || 'en';
    // ---- #341 ----
    step(`#341: the computer's language (${P.lang}) is shown, whatever an older version saved`, sdk.locale.get().lang === sysLang, `${sdk.locale.get().lang}; pick ${JSON.stringify(sdk.settings.get().loginLanguage)}`);
    step('#341: nothing counts as picked', (sdk.settings.get().loginLanguage || null) === null);
    step('the user and the password field', !!textId('Ana Scene'));
    await shot('login');

    {
    // ---- 0.8.10: the search field on top of the language list ----
    const ui = sdk.locale.get().lang;
    const total = langs().length;
    const typeText = async (s) => { for (const ch of [...s]) await key(ch, ch); };
    const clearField = async () => { for (let i = 0; i < 12; i++) await key('Backspace'); };
    const hl = (row) => String(P.bg.get(row) || '');
    let l = await openLang();
    step('search: the field has the keys as the list opens', !!l && sdk.hasTextFocus());
    step('search: its hint is shown', !!textId(sdk.t('greeter.langSearch')), sdk.t('greeter.langSearch'));
    if (l) {
      const ruRow = l.rows.find((r) => r.id === 'ru');
      const en = ruRow && [...P.texts].some(([raw, s]) => s === 'Russian' && P.parent.get(raw) && P.parent.get(P.parent.get(P.parent.get(raw))) === ruRow.row);
      step(`search: Русский has its English name beside it in ${ui} (Русский · Russian)`, ui === 'ru' ? !en : !!en);
      await shot(`search-open-${ui}`);
      for (const q of ['rus', 'Russian', 'Русский', 'ru']) {
        await typeText(q);
        const got = list();
        const ids = got ? got.rows.map((r) => r.id) : [];
        const firstRow = got && got.rows.slice().sort((a, b) => box(a.row)[1] - box(b.row)[1])[0];
        step(`search: "${q}" finds Русский first`, !!firstRow && firstRow.id === 'ru', ids.join(','));
        if (q === 'rus') await shot(`search-rus-${ui}`);
        await clearField();
      }
      await typeText('zzqx');
      step('search: nothing found says "No language found"', !list() && !!textId(sdk.t('greeter.langNone')), sdk.t('greeter.langNone'));
      await shot(`search-none-${ui}`);
      await key('Escape');
      const back = list();
      step('search: Escape with text clears it, the list stays open with every language', !!back && back.rows.length === total && sdk.hasTextFocus(), `${back ? back.rows.length : 'closed'} rows`);
      await typeText('espa');
      await key('ArrowUp'); await key('ArrowDown');
      const before2 = sdk.locale.get().lang;
      await key('Escape'); await key('Escape');
      step('search: Escape twice closes, nothing picked', !list() && sdk.locale.get().lang === before2);
    }
    // QA 228: the highlight follows the pointer after the wheel moved the rows under it
    l = await openLang();
    const fits = !!l && l.rows.every((r) => inView(l, r.id));
    if (l && !fits) {
      const v2 = box(l.view);
      const x = v2[0] + v2[2] / 2, y = v2[1] + Math.round(v2[3] / 2);
      const under = () => list().rows.find((r) => { const b = box(r.row); return b && y >= b[1] && y < b[1] + b[3]; });
      const r0 = under();
      ev('move', r0.row, x, y); await sleep(300);
      const was = hl(r0.row);
      step('hover: the row under the pointer is highlighted', !!was && was !== 'transparent', was);
      // down the list, or up when it opened at its end (Arabic is near the end)
      const lastIn = inView(list(), list().rows.slice().sort((a, b) => box(b.row)[1] - box(a.row)[1])[0].id);
      for (let i = 0; i < 3; i++) { ev('wheel', r0.row, x, y, lastIn ? 1 : -1); await sleep(60); }
      await sleep(500);
      const r1 = under();
      step('hover: after the wheel the highlight is on the row now under the still pointer, not the old one',
        !!r1 && r1.id !== r0.id && hl(r1.row) === was && hl(r0.row) !== was, `${r0.id} → ${r1 && r1.id}: ${hl(r0.row)} / ${r1 && hl(r1.row)}`);
      await shot(`hover-after-wheel-${ui}`);
    } else step('hover: the list scrolls at this size', fits, 'it fits whole: nothing to scroll');
    if (list()) await key('Escape');
    }

    // ---- #337: the language list ----
    let l = await openLang();
    step('the language list opens', !!l);
    if (!l) { log('done'); return; }
    const total = langs().length;
    const v = box(l.view), p = box(l.panel);
    step(`every shipped language has a row (${total})`, l.rows.length === total, String(l.rows.length));
    step('#337: the list is inside the display, above the buttons', p[1] >= 12 - 0.6 && p[1] + p[3] <= H - 58 + 0.6 && p[0] >= 0 && p[0] + p[2] <= W, `y ${Math.round(p[1])}..${Math.round(p[1] + p[3])} of ${H}`);
    step('#337: it opens with the checked language in sight', inView(l, sysLang), sysLang);
    const fits = l.rows.every((r) => inView(l, r.id));
    log(`the list ${fits ? 'fits whole' : 'scrolls'}: view ${Math.round(v[3])} px, ${l.rows.filter((r) => inView(l, r.id)).length} of ${total} rows in sight`);
    await shot('languages-open');
    // the wheel: to the top (English first), to the end
    await wheel(l, 3);
    l = list();
    step('#337: the wheel reaches the first language (English)', inView(l, 'en') && inView(l, 'es') && inView(l, 'pt'));
    await shot('languages-top');
    await wheel(l, -3);
    l = list();
    const lastId = l.rows.reduce((a, r) => (box(r.row)[1] > box(a.row)[1] ? r : a), l.rows[0]).id;
    step('#337: the wheel reaches the last language', inView(l, lastId), lastId);
    await shot('languages-end');
    // every language can be brought into sight with the arrows, one by one, from the top
    await key('Home'); l = list();
    step('#337: Home shows the first language', inView(l, 'en'));
    await key('End'); l = list();
    step('#337: End shows the last language', inView(l, lastId));
    await key('PageUp'); await key('PageUp'); await key('PageUp'); await key('PageUp'); l = list();
    step('#337: Page Up goes back to the top', inView(l, 'en'));
    await key('PageDown'); await key('PageDown'); l = list();
    step('#337: Page Down moves on', fits || !inView(l, 'en'));
    // each language, by its arrow position: after Home, k presses of ↓ highlight the k-th row, which must be in sight
    await key('Home');
    const order = list().rows.slice().sort((a, b) => box(a.row)[1] - box(b.row)[1]).map((r) => r.id);
    let allReach = true, miss = '';
    for (let k = 0; k < order.length; k++) { l = list(); if (!inView(l, order[k])) { allReach = false; miss = miss || order[k]; } await key('ArrowDown'); }
    step('#337: the arrows bring every language into sight, one after another', allReach, miss);
    l = list();
    step('#337: after the last one ↓ goes round to the first', inView(l, 'en'));
    // typing a name: Français, then Enter picks it
    await key('f', 'f'); await key('r', 'r'); l = list();
    step('#337: typing "fr" shows Français', inView(l, 'fr'));
    await shot('languages-typed');
    await key('Enter');
    await sleep(1500);
    step('#337: Enter picks it and closes the list', sdk.locale.get().lang === 'fr' && !list(), sdk.locale.get().lang);
    step('#341: a language picked in the menu is kept as the pick', sdk.settings.get().loginLanguage === 'fr' && sdk.settings.get().language === 'fr');
    // the next hello (every 10 s; asked now) keeps it, and so does a change of the computer's language
    lord.greeter.send(JSON.stringify({ t: 'hello' })); await sleep(900);
    P.lang = 'es_AR.UTF-8';
    lord.greeter.send(JSON.stringify({ t: 'hello' })); await sleep(900);
    step('#341: the pick stays when the computer\'s language changes', sdk.locale.get().lang === 'fr');
    await shot('picked-french');
    // picking the computer's own language (Español now) follows the computer again
    l = await openLang();
    step('the list opens again with Français in sight', !!l && inView(l, 'fr'));
    if (l) { await key('Home'); await key('ArrowDown'); await key('Enter'); await sleep(1500); }
    step('#341: picking the computer\'s own language removes the pick', sdk.locale.get().lang === 'es' && (sdk.settings.get().loginLanguage || null) === null, `${sdk.locale.get().lang}, ${JSON.stringify(sdk.settings.get().loginLanguage)}`);
    P.lang = 'de_DE.UTF-8';
    lord.greeter.send(JSON.stringify({ t: 'hello' })); await sleep(1500);
    step('#341: a change in Settings → Language & Region is followed', sdk.locale.get().lang === (langs().some((x) => x.id === 'de') ? 'de' : 'en'), sdk.locale.get().lang);
    await shot('followed');
    // Esc closes and leaves the language alone; a click outside too
    l = await openLang();
    const before = sdk.locale.get().lang;
    await key('ArrowDown'); await key('Escape');
    step('Esc closes the list and picks nothing', !list() && sdk.locale.get().lang === before);
    l = await openLang();
    if (l) { ev('move', 0, 30, 30); const any = textId('Ana Scene'); const b = box(any); ev('down', any, b[0], b[1]); ev('up', any, b[0], b[1]); await sleep(300); }
    // (a click on the backdrop: the node under the pointer is the backdrop itself; the list's own handler is checked by a row click below)
    // (0.8.10) the press on the name took the keys from the list's search field, as a press outside it does: the list's
    // button closes it (a real click there lands on the backdrop, which closes it too)
    if (list()) { await key('Escape'); }
    if (list()) { const pill = textId(nameOf(sdk.locale.get().lang)); if (pill) await click(pill); }
    // a row click picks it: Arabic, right to left
    l = await openLang();
    let dbgAr = l ? '' : 'not open';
    if (l) { await key('End'); await key('Home'); l = list(); const ar = l.rows.find((r) => r.id === 'ar'); if (ar) { while (!inView(list(), 'ar')) { await key('PageDown'); if (inView(list(), lastId)) break; } await click(list().rows.find((r) => r.id === 'ar').row); await sleep(1500); } }
    if (langs().some((x) => x.id === 'ar')) {
      step('a click on a row picks it (Arabic)', sdk.locale.get().lang === 'ar' && sdk.settings.get().loginLanguage === 'ar', `${sdk.locale.get().lang} ${dbgAr}`);
      l = await openLang();
      step('Arabic: the list opens with it in sight', !!l && inView(l, 'ar'));
      if (l) {
        const r = l.rows.find((x) => x.id === 'ar'), tb = box(r.text), rb = box(r.row);
        step('Arabic: the rows are mirrored (the name ends at the row\'s right, the check mark\'s side is the right)', tb[0] + tb[2] / 2 > rb[0] + rb[2] / 2 - 30 && tb[0] + tb[2] <= rb[0] + rb[2] - 10 - 12 - 8 + 1,
          `name ${Math.round(tb[0])}..${Math.round(tb[0] + tb[2])}, row ${Math.round(rb[0])}..${Math.round(rb[0] + rb[2])}`);
        const pb = box(l.panel);
        step('Arabic: the list is inside the display', pb[1] >= 12 - 0.6 && pb[1] + pb[3] <= H - 58 + 0.6 && pb[0] >= 0 && pb[0] + pb[2] <= W);
        await shot('languages-arabic');
        await key('Escape');
      }
    }
    // ---- the keyboard layout list (the same component) ----
    const kb = textId('ES') || textId('US') || textId('EN');
    step('the keyboard layout button (two layouts)', !!kb);
    if (kb) {
      await click(kb);
      await sleep(600);
      await shot('keyboard-list');
      await key('ArrowDown'); await key('Enter'); await sleep(600);
      step('the keyboard list: ↓ and Enter change the layout', sdk.settings.get().keyboardIndex === 1, String(sdk.settings.get().keyboardIndex));
    }
    // ---- the password field has the keys again; nothing but hellos left the screen ----
    const others = P.sent.filter((m) => !m || m.t !== 'hello');
    step('no sign-in, restart or power request was sent by any of this', others.length === 0, JSON.stringify(others).slice(0, 120));
    step('the keys go back to the password field', sdk.hasTextFocus());
    await shot('end');
    log('done');
  })().catch((e) => { log(`driver failed missing (${e && e.message})`); log('done'); });
})();
