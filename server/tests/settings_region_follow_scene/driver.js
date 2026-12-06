// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_region_follow_scene (QA 228, build
// 0.8.9.6.4~vm228). Three things the QA run found in Settings:
//   F1  Appearance → Categories put one card per row where two fit (the grid's 1 px border was left out of the cards'
//       width): at several window widths, the first row holds as many cards as the grid's inside has room for.
//   F2  adding a language moved the region to that language's for good: with LANG=es_AR from the installer
//       (setup.sh) and no region chosen, French added through the pop-up moves LANG and the region to fr_FR, Spanish made
//       primary again brings es_AR back, removing French keeps it, and nothing is saved as a choice; then a region
//       picked with Change… (es_MX) is saved and a new primary language leaves it.
//   F3  after a language change Settings showed the page it was first opened on (Appearance here) instead of Language
//       & Region: it is opened on Appearance, Language & Region is picked in the sidebar, and every change keeps it.
// Everything happens in the scene's private home (its own ~/.config/locale.conf). Needs fr_FR, es_AR and es_MX generated
// on the computer running it (no locale-gen here); a missing one is reported. Run it in es at SCENE_SIZE=1600x1700 (the
// categories are low on the page). Lines start with "APP-SCENE".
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
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(600);
    const id = await sdk.media.screenshot('screenshots');
    const res = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${res && res.ok !== false ? 'saved' : 'failed'}`);
  };
  const type = async (s) => { for (const ch of s) { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); await sleep(25); } await sleep(700); };
  const win = () => (sdk.windows.get() || []).find((x) => x.app === 'settings');
  const prefs = () => sdk.preferredLanguages();
  const lang = () => { try { return String(lord.locale.get().user.LANG || ''); } catch (e) { return `failed: ${e.message}`; } };
  const region = () => sdk.locale.get().region;
  const saved = () => sdk.settings.get().region;
  const onLanguagePage = () => !!textId(sdk.t('settings.lang.preferred')) && !!textId(sdk.t('settings.region.title'));
  const btn = (key) => { const id = textId(t(key)); return id ? up(id, 1) : null; };
  const nameOf = (id) => sdk.languages().find((l) => l.id === id).name;
  const rowOf = (id) => { const x = textIds(nameOf(id)).find((y) => { const b = box(up(y, 1)); return b && b[3] >= 40 && b[3] <= 44; }); return x ? up(x, 1) : null; };
  const have = (r) => { try { return lord.locale.available().some((l) => sdk.regionOf(l.name) === r && l.generated); } catch (e) { return false; } };
  const state = () => `prefs ${prefs().join(',')}; LANG ${lang()}; region ${region()}; saved ${saved() || '(none)'}`;

  // the categories' grid: the box after the "Categories" header; its cards per row, and how many fit in it
  const grid = () => {
    const h = textId(sdk.t('settings.appearance.categories'));
    const head = up(h, 1), col = up(h, 2);
    const g = [...(P.kids.get(col) || [])].find((k) => k !== head && box(k));
    return g || null;
  };
  const rows = (g) => {
    const ys = [...(P.kids.get(g) || [])].map(box).filter(Boolean).map((b) => Math.round(b[1]));
    const first = Math.min(...ys);
    return { cards: ys.length, first: ys.filter((y) => Math.abs(y - first) < 2).length };
  };

  (async () => {
    await sleep(2500);
    for (const r of ['es_AR', 'fr_FR', 'es_MX']) step(`${r} is generated on this computer`, have(r));
    log(`start: ${state()}`);

    // ---- F1: Settings opened on Appearance (as from the desktop's menu), the categories at several widths ----
    sdk.wm.open('settings', { args: { section: 'appearance' } });
    await sleep(3000);
    for (const want of [880, 1000, 1280, 760, 700, 620]) {
      const w = win();
      sdk.wm.resize(w.id, want, 1560);          // tall, so the categories are in the shots (SCENE_SIZE=1600x1700)
      sdk.wm.center(w.id);
      await sleep(1800);
      const g = grid(), b = box(g);
      if (!b) { step(`window ${want}: the categories' grid`, false); continue; }
      const { cards, first } = rows(g);
      // inside the grid: its width less 2 × 14 px of padding and 2 × 1 px of border; cards are at least 200 px, 14 apart
      const room = b[2] - 30;
      const fit = Math.max(1, Math.min(cards, Math.floor((room + 14) / (200 + 14))));
      const cw = box([...(P.kids.get(g) || [])][0]);
      log(`window ${want}: grid ${Math.round(b[2])} px, ${cards} cards ${cw ? Math.round(cw[2]) : '?'} px wide, ${first} in the first row`);
      step(`window ${want}: the first row holds every card that fits (${fit})`, first === fit || (first >= 2 && first >= Math.floor((room + 14) / (220 + 14))));
      if (want === 880 || want === 700) await shot(`appearance-categories-${want}`);
    }

    // ---- F3: Language & Region picked in the sidebar ----
    { const w = win(); sdk.wm.resize(w.id, 1040, 800); sdk.wm.center(w.id); await sleep(1200); }
    const side = textId(sdk.t('settings.section.language'));
    await click(up(side, 1), 1500);
    step('Language & Region opened from the sidebar', onLanguagePage());
    await shot('language-start');

    // ---- F2: French added (it goes first) ----
    await click(btn('addButton'));
    await type('fran');
    const fr = textIds('Français').map((id) => up(id, 1)).find((id) => { const b = box(id); return b && b[3] <= 30; });
    await click(fr, 3500);
    log(`French added: ${state()}`);
    step('French is the first language', prefs()[0] === 'fr' && sdk.locale.get().lang === 'fr');
    step('F3: Settings stays on Language & Region after the change', onLanguagePage());
    step('F2: LANG and the region follow to fr_FR', lang() === 'fr_FR.UTF-8' && region() === 'fr_FR', `${lang()} / ${region()}`);
    step('F2: and nothing is saved as a region choice', !saved());
    await shot('french-added');

    // ---- Spanish primary again ----
    await click(rowOf('es'));
    await click(btn('makePrimary'), 3500);
    log(`Spanish primary again: ${state()}`);
    step('Spanish is the first language', prefs()[0] === 'es' && sdk.locale.get().lang === 'es');
    step('F3: still on Language & Region', onLanguagePage());
    step('F2: LANG and the region back to es_AR', lang() === 'es_AR.UTF-8' && region() === 'es_AR', `${lang()} / ${region()}`);
    step('F2: still nothing saved', !saved());
    // the region row says the same region as LANG
    step('the Region row names es_AR', textIds(sdk.regionLabel ? sdk.regionLabel('es_AR', sdk.tOptional) : 'es_AR').length > 0 || [...P.texts.values()].some((s) => s.includes('(es_AR)')));

    // ---- French removed ----
    await click(rowOf('fr'));
    await click(btn('removeButton'), 3500);
    log(`French removed: ${state()}`);
    step('French left the list', !prefs().includes('fr'));
    step('F2: es_AR stays', lang() === 'es_AR.UTF-8' && region() === 'es_AR' && !saved(), `${lang()} / ${region()}`);
    step('F3: still on Language & Region', onLanguagePage());
    await shot('french-removed');

    // ---- a region the person picks is saved, and a new first language leaves it ----
    const change = textIds(sdk.t('settings.change')).find((id) => { const b = box(id); const h = box(textId(sdk.t('settings.region.title'))); return b && h && b[1] > h[1] && b[1] < h[1] + 90; });
    await click(up(change, 1), 1000);
    await type('es_MX');
    const mx = [...P.texts.entries()].filter(([, s]) => s.includes('(es_MX)')).map(([raw]) => up(P.parent.get(raw), 1)).find((id) => box(id));
    await click(mx, 2000);
    log(`es_MX picked: ${state()}`);
    step('Change… → es_MX: LANG, the region and the saved choice are es_MX', lang() === 'es_MX.UTF-8' && region() === 'es_MX' && saved() === 'es_MX', state());
    await click(btn('addButton'));
    await type('fran');
    const fr2 = textIds('Français').map((id) => up(id, 1)).find((id) => { const b = box(id); return b && b[3] <= 30; });
    await click(fr2, 3500);
    log(`French added over es_MX: ${state()}`);
    step('a chosen region stays when French goes first', prefs()[0] === 'fr' && lang() === 'es_MX.UTF-8' && region() === 'es_MX' && saved() === 'es_MX', state());
    step('F3: still on Language & Region', onLanguagePage());
    await shot('chosen-region-kept');
    log('done');
  })().catch((e) => { log(`driver failed missing (${e && e.message})`); log('done'); });
})();
