// driver.js — goes after the theme bundle in tests/app_scene_headless.sh android_store_scene: the Store's "Android apps"
// section (mockup 4; the contract of 2026-12-08) over the made-up lord.android.store of pre.js, with the real source
// (sdk/androidstore.js) and pages (apps/store/androidpages.js): the home (banner, cards, the ARM-only app said as such,
// one card per package, a job started before the Store opened), an install by a click (its phases, then Open), an
// install outside a click refused, an app's page (credit, anti-features, permissions, screenshots, source code), the
// section's Installed (an update, Remove asked first), its Settings (the repositories), Store → Updates and Store →
// Installed's Android chip; in right to left the progress bar fills from the right. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  // every node on screen showing exactly `label` (its text node's parent, the Text)
  // a node still in the tree: its ancestors reach the same top as the Store's sidebar (a removed subtree keeps its own
  // nodes in pre.js's maps: only its root is destroyed)
  const top = (id) => { let x = id; for (let i = 0; i < 200 && P.parent.has(x); i++) x = P.parent.get(x); return x; };
  let liveTop = null;
  const live = (id) => { if (liveTop == null) return true; return top(id) === liveTop; };
  const allText = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id) && live(id)) out.push(id); } return out; };
  const shownText = (label) => allText(label)[0] || null;
  // boxes not inside another one of the list (a button's label and the button itself are one control)
  const within = (a, b) => a !== b && a[0] >= b[0] - 0.5 && a[1] >= b[1] - 0.5 && a[0] + a[2] <= b[0] + b[2] + 0.5 && a[1] + a[3] <= b[1] + b[3] + 0.5;
  const outer = (boxes) => boxes.filter((a) => !boxes.some((b) => within(a, b)));
  const shownStart = (prefix) => { for (const [raw, s] of P.texts) if (s.startsWith(prefix)) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const up = (id, n) => { let x = id; for (let i = 0; i < n && x; i++) x = P.parent.get(x); return x; };
  const inside = (id, anc) => { for (let x = id; x; x = P.parent.get(x)) if (x === anc) return true; return false; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  // a person's click: lord-server's "real input" is the made-up store's __sceneClick, set only around these events
  const press = async (id) => {
    const r = box(id); const [x, y] = [r[0] + r[2] / 2, r[1] + r[3] / 2];
    globalThis.__sceneClick = true;
    try { ev('move', id, x, y); ev('down', id, x, y, 0); ev('up', id, x, y, 0); } finally { globalThis.__sceneClick = false; }
    await sleep(500);
  };
  // the control showing `label` inside the card of the app named `name` (name → its column → the row → the card)
  const cardOf = (name) => { const n = shownText(name); return n ? up(n, 3) : null; };
  const inCard = (name, label) => {
    const card = cardOf(name);
    if (!card) return null;
    return allText(label).find((id) => inside(id, card)) || null;
  };
  let shotN = 0;
  const shot = async (name) => {
    shotN++;
    await sleep(900);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${shotN}.png`, { format: 'png' }) : null;
    log(`shot ${shotN} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const rtl = sdk.direction() === 'rtl';
  const A = sdk.androidStore;
  const openStore = async (args) => { sdk.wm.open('store', { args }); await sleep(1800); };
  (async () => {
    await sleep(3000);
    sdk.refreshApps();
    step('source: the section is on when lord.android.store is available', sdk.androidState.get().available === true);
    await openStore({ page: 'src:android' });
    for (let i = 0; i < 20 && !A.state.get().loaded; i++) await sleep(250);
    { const d = shownText(sdk.t('store.page.discover')); if (d) liveTop = top(d); }
    // "Soon" stays only on Wine's row: Android's row is live
    step('sidebar: Android apps is live, not "Soon"', !!shownText(sdk.t('store.src.android')) && allText(sdk.t('store.soon')).length === 1);
    step('home: the heading', allText(sdk.t('store.src.android')).length >= 2);
    step('home: the subtitle', !!shownText(sdk.t('store.android.subtitle')));
    step('home: the banner', !!shownText(sdk.t('store.android.bannerTitle')));
    step('home: the sources and the trademark', !!shownText(sdk.t('store.android.sources')));
    const names = ['Melody', 'Armada', 'Adsy', 'Vulnr', 'Parley', 'Jotter', 'Waypoint', 'Courier', 'Tidewater'];
    step('home: the origins\' chips (All, F-Droid, IzzyOnDroid, Vendor apps)', !!shownText(sdk.t('android.store.originAll')) && !!shownText(sdk.t('android.origin.commercial')));
    step('home: the cards', names.every((nm) => shownText(nm)), names.filter((nm) => !shownText(nm)).join(', '));
    // ws235: the index gives these in English only (pre.js): LordOS's own names in the person's language
    step('categories: named in the person\'s language', ['games', 'writing', 'navigation'].every((k) => shownText(sdk.t(`android.cat.${k}`))),
      ['games', 'writing', 'navigation'].filter((k) => !shownText(sdk.t(`android.cat.${k}`))).join(', '));
    const list = A.state.get().list;
    step('catalog: read again on lord-server\'s load event (empty at first, ws237)', globalThis.__androidStoreEmptyFirst === true && list.length > 0);
    step('one card per package, F-Droid first, also in IzzyOnDroid', list.filter((a) => a.id === 'org.example.melody').length === 1
      && list.find((a) => a.id === 'org.example.melody').repo === 'fdroid' && list.find((a) => a.id === 'org.example.melody').alsoIn.join() === 'izzyondroid');
    step('ARM-only: says it won\'t run, no Install', !!inCard('Armada', sdk.t('android.compat.wontRun')) && !inCard('Armada', sdk.t('android.action.install')));
    step('installed with an update: Update', !!inCard('Parley', sdk.t('android.action.update')));
    step('a job started before the Store opened shows its phase', !!shownText(sdk.t('android.phase.download', { pct: 42 })));
    // (the cards came with the load event, their icons a moment after)
    const pics = () => Object.values(sdk.androidStore.assets.get()).filter((f) => typeof f === 'string' && f.endsWith('.png')).length;
    for (let i = 0; i < 20 && pics() < 4; i++) await sleep(250);
    step('icons: the catalog pictures came through asset()', Object.values(sdk.androidStore.assets.get()).filter((f) => typeof f === 'string' && f.endsWith('.png')).length >= 4);
    step('home: no error line (a second refresh while one runs is not a failure)', !shownStart(sdk.t('android.err.other', { code: '' }).slice(0, 8)) && !A.state.get().msg);
    step('Updates badge counts Android', !!shownText(sdk.t('store.page.updates')) && sdk.androidModel.updatesOf(A.state.get().list, A.state.get().record).length === 1);
    await shot('home');

    // the progress bar fills from the start side (the right one in right to left)
    const phase = shownText(sdk.t('android.phase.download', { pct: 42 }));
    if (phase) {
      const col = P.parent.get(phase);
      const kids = [...P.parent.entries()].filter(([c, p]) => p === col && c !== phase).map(([c]) => c);
      const bar = kids.find((k) => box(k));
      const fill = bar ? [...P.parent.entries()].filter(([, p]) => p === bar).map(([c]) => c).find((k) => box(k)) : null;
      const b = bar && box(bar), f = fill && box(fill);
      const ok = !!(b && f) && (rtl ? Math.abs((f[0] + f[2]) - (b[0] + b[2])) <= 1 : Math.abs(f[0] - b[0]) <= 1) && f[2] < b[2];
      step(`progress bar fills from the ${rtl ? 'right' : 'left'}`, ok, b && f ? `bar ${b.join(',')} fill ${f.join(',')}` : 'not found');
    } else step('progress bar fills from the start side', false, 'no bar');

    // an install outside a person's click is refused (lord-server's rule, kept by the made-up store)
    const jot = list.find((a) => a.id === 'org.example.jotter');
    step('install outside a click: refused', A.install(jot) === false && A.state.get().msg && A.state.get().msg.key === 'android.err.notPerson');
    A.clearMsg();
    // install by a click
    const inst = inCard('Jotter', sdk.t('android.action.install'));
    if (inst) await press(inst);
    const calls = globalThis.__androidStoreCalls;
    step('install by a click: the native call ran inside it', calls.some((c) => c[0] === 'install' && c[2] === 'org.example.jotter' && c[4] === true));
    await sleep(800);
    step('install: its phase shows on the card', !!shownStart(sdk.t('android.phase.download', { pct: 30 }).slice(0, 6)) || !!A.state.get().jobs['org.example.jotter']);
    await shot('installing');
    for (let i = 0; i < 40 && A.state.get().jobs['org.example.jotter']; i++) await sleep(250);
    await sleep(600);
    step('install: done, the record read again', !!A.state.get().record['org.example.jotter']);
    step('install: the card says Open', !!inCard('Jotter', sdk.t('android.action.open')));
    // QA round 2 N-1: Open right after an install, before the launcher entry is written, says it is opening (it used to
    // do nothing and say nothing)
    {
      const ob = inCard('Jotter', sdk.t('android.action.open'));
      if (ob) await press(ob);
      await sleep(400);
      step('Open before the launcher entry: the button says it is opening', !!inCard('Jotter', sdk.t('android.action.opening')) && A.state.get().opening.includes('org.example.jotter'));
    }

    // ws237: Android stopped while an install waited for it: the card says why (not only the app's page), and so does
    // Store → Installed, where the app has no row
    const offBtn = inCard('Offline', sdk.t('android.action.install'));
    if (offBtn) await press(offBtn);
    for (let i = 0; i < 40 && A.state.get().jobs['org.example.offline']; i++) await sleep(250);
    await sleep(600);
    const notRunning = sdk.t('android.err.notRunning');
    step('a failed install says why on its card', !!inCard('Offline', notRunning) && !!inCard('Offline', sdk.t('android.action.install')));
    // ws239: the reason goes under the card's whole row, wrapped and whole inside the card (it used to sit in the name's
    // narrow column, five lines, the last one cut)
    {
      const card = cardOf('Offline'), why = inCard('Offline', notRunning), cb = card && box(card), wb = why && box(why);
      const btn = inCard('Offline', sdk.t('android.action.install')), bb = btn && box(btn);
      const whole = cb && wb && wb[1] >= cb[1] - 0.5 && wb[1] + wb[3] <= cb[1] + cb[3] + 0.5 && wb[0] >= cb[0] - 0.5 && wb[0] + wb[2] <= cb[0] + cb[2] + 0.5;
      step('the failure on its card: under the row, the card\'s full width, whole inside it', !!(whole && bb && wb[1] >= bb[1] + bb[3] - 0.5 && wb[2] >= (cb[2] - 30) * 0.95),
        cb && wb ? `card ${cb.map(Math.round)} text ${wb.map(Math.round)}` : 'no box');
    }
    await shot('card-failed');
    await openStore({ page: 'installed' });
    step('Store → Installed: a failed install named above the list', !!shownText(notRunning) && !!shownText('Offline'));
    // ws240: Android started again: "Android isn't running" goes (it stayed at the top until the Store restarted)
    globalThis.__sceneAndroidOff = true;
    sdk.refreshAndroidSys();
    await sleep(300);
    step('the "not running" message stays while Android is stopped', !!shownText(notRunning));
    globalThis.__sceneAndroidOff = false;
    sdk.refreshAndroidSys();
    await sleep(600);
    step('the "not running" message goes once Android runs again', !shownText(notRunning) && !A.state.get().msg);
    await openStore({ page: 'src:android' });
    A.clearMsg();

    // an app's page: Adsy (IzzyOnDroid, anti-features)
    const adsy = shownText('Adsy');
    if (adsy) await press(adsy);
    await sleep(1500);
    step('page: the credit', !!shownStart('Example Developers') && [...P.texts.values()].some((s) => s.includes(sdk.t('android.store.from.izzyondroid'))));
    step('page: whether it runs here', !!shownText(sdk.t('android.compat.native')));
    step('page: anti-features said plainly', ['Ads', 'Tracking', 'NonFreeNet'].every((a) => shownText(sdk.t(`android.anti.${a}`))));
    step('page: permissions as groups', ['camera', 'location', 'network'].every((g) => shownText(sdk.t(`android.perm.${g}`))) && !!shownText(sdk.t('android.perm.more', { n: 2 })));
    step('page: the description', !!shownText('Adsy shows what is near you.') && !!shownText('• Maps of the street'));
    step('page: the source code link', !!shownText(sdk.t('android.store.source')));
    step('page: version and size', !!shownText('1.5') && !!shownText(sdk.t('android.store.size')));
    step('page: the screenshots asked for', Object.keys(A.assets.get()).some((k) => k.includes('org.example.adsy|shot|1')));
    await shot('app-page');

    // "Comerciales": Courier's page names its vendor, where the file comes from, the owner line and Google services
    await openStore({ page: 'src:android' });
    const cou = shownText('Courier');
    if (cou) await press(cou);
    await sleep(1500);
    step('commercial page: the vendor', !!shownText(sdk.t('android.comm.vendor', { vendor: 'Courier Labs, Inc.' })));
    step('commercial page: the host, as text', !!shownText(sdk.t('android.comm.host', { host: 'updates.courier.example' })));
    step('commercial page: the owner line (whom the name belongs to)', !!shownText(sdk.t('android.comm.trademark', { name: 'Courier', owner: 'Courier Foundation' })));
    step('commercial page: notifications need Google services', !!shownText(sdk.t('android.comm.gmsPush')));
    step('commercial page: the latest version', !!shownText(sdk.t('android.comm.latest', { version: '8.37.3' })));
    step('commercial page: no permissions or licence rows', !shownText(sdk.t('android.store.permissions')) && !shownText(sdk.t('android.store.license')));
    await shot('commercial-page');
    const ci = allText(sdk.t('android.action.install')).pop();
    if (ci) await press(ci);
    step('commercial install by a click: the latest (code 0), inside the click', calls.some((c) => c[0] === 'install' && c[1] === 'commercial' && c[2] === 'org.example.courier' && c[3] === 0 && c[4] === true));
    for (let i = 0; i < 40 && A.state.get().jobs['org.example.courier']; i++) await sleep(250);
    await openStore({ page: 'src:android' });
    const tid = shownText('Tidewater');
    if (tid) await press(tid);
    await sleep(1200);
    step('commercial page without a trademark owner: the vendor line only', !!shownText(sdk.t('android.comm.vendor', { vendor: 'Tidewater GmbH' })) && !shownText(sdk.t('android.comm.trademark', { name: 'Tidewater', owner: '' })) && !shownText(sdk.t('android.comm.gmsPush')));
    step('commercial page: a fixed URL\'s version is known after the download', !!shownText(sdk.t('android.comm.afterDownload')));

    // an app installed from one origin, under the other's chip: "Installed from …" and Open, never an Install or Update
    // lord-server refuses (android.otherOrigin)
    await openStore({ page: 'src:android' });
    const chipOf = async (label) => { const c = allText(label).pop(); if (c) await press(c); await sleep(600); return !!c; };
    const fromLine = (o) => sdk.t('android.action.installedFrom', { origin: o });
    const noBuy = (nm) => !inCard(nm, sdk.t('android.action.install')) && !inCard(nm, sdk.t('android.action.update'));
    step('All: Harbor (from F-Droid) and Ferry (from Vendor apps) without an origin line', !!shownText('Harbor') && !!shownText('Ferry')
      && !inCard('Harbor', fromLine('F-Droid')) && !inCard('Ferry', fromLine(sdk.t('android.origin.commercial'))));
    const commChip = await chipOf(sdk.t('android.origin.commercial'));
    step('Vendor apps chip: Harbor says it was installed from F-Droid, Open only', commChip && !!inCard('Harbor', fromLine('F-Droid'))
      && !!inCard('Harbor', sdk.t('android.action.open')) && noBuy('Harbor'));
    step('Vendor apps chip: Courier (installed from it) has no origin line', !!shownText('Courier') && !inCard('Courier', fromLine('F-Droid')));
    await shot('vendor-chip-installed-elsewhere');
    const fdChip = await chipOf('F-Droid');
    step('F-Droid chip: Ferry says it was installed from Vendor apps, Open only (F-Droid\'s newer code not offered)', fdChip
      && !!inCard('Ferry', fromLine(sdk.t('android.origin.commercial'))) && !!inCard('Ferry', sdk.t('android.action.open')) && noBuy('Ferry'));
    step('F-Droid chip: no install call was made for Ferry or Harbor', !calls.some((c) => c[0] === 'install' && /ferry|harbor/.test(c[2])));
    await shot('fdroid-chip-installed-elsewhere');
    // its page: the same line, Open
    const fer = shownText('Ferry');
    if (fer) await press(fer);
    await sleep(1200);
    step('Ferry\'s page: no Install or Update', !allText(sdk.t('android.action.install')).length && !allText(sdk.t('android.action.update')).length);
    // F-Droid off: Harbor's only row is the commercial one; its card (All) and its page say where it came from
    await openStore({ page: 'src:android' });
    await chipOf(sdk.t('android.store.originAll'));
    A.setRepo('fdroid', false);
    await sleep(800);
    step('F-Droid off: Harbor\'s card says it was installed from F-Droid, Open only', !!inCard('Harbor', fromLine('F-Droid'))
      && !!inCard('Harbor', sdk.t('android.action.open')) && noBuy('Harbor'));
    const har = shownText('Harbor');
    if (har) await press(har);
    await sleep(1200);
    step('F-Droid off: Harbor\'s page says it too, no Install or Update', !!shownText(fromLine('F-Droid'))
      && !allText(sdk.t('android.action.install')).length && !allText(sdk.t('android.action.update')).length);
    await shot('page-installed-elsewhere');
    A.setRepo('fdroid', true);
    await sleep(800);
    await openStore({ page: 'src:android' });

    // Vulnr: a known vulnerability asks first
    await openStore({ page: 'src:android' });
    const vul = inCard('Vulnr', sdk.t('android.action.install'));
    if (vul) await press(vul);
    await sleep(1200);
    step('known vulnerability: its page, never an install at once', !calls.some((c) => c[0] === 'install' && c[2] === 'org.example.vulnr') && !!shownText(sdk.t('android.anti.KnownVuln')));
    const again = allText(sdk.t('android.action.install')).pop();
    if (again) await press(again);
    step('known vulnerability: asked again', !!shownText(sdk.t('android.store.knownVulnAsk')));
    await shot('known-vuln');

    // Store → Updates: Parley
    await openStore({ page: 'updates' });
    step('Updates: the Android apps with an update', !!shownText(sdk.t('android.store.updatesTitle')) && !!shownText('Parley'));
    await shot('updates');

    // Store → Installed: the Android chip, Parley's row with its version, Update and one Remove (the Store's, not Debian's)
    await openStore({ page: 'installed' });
    step('Store → Installed: the Android apps chip', allText(sdk.t('store.src.android')).length >= 2);
    step('Store → Installed: Parley\'s version', !!shownText(sdk.t('store.kindVersion', { kind: sdk.t('store.kind.android'), v: '1.10' })));
    // its Android filter (the page's `filter` argument, as Settings and Search open it)
    await openStore({ page: 'installed', filter: 'android' });
    // the buttons on Parley's line (by where they are: the row is the filter's only one)
    const py = (() => { const p = allText('Parley').map(box).find(Boolean); return p ? p[1] + p[3] / 2 : -1; })();
    // distinct places (a text can be reached twice through the node maps)
    const onRow = (label) => outer(allText(label).map(box).filter((b) => Math.abs(b[1] + b[3] / 2 - py) < 24)).length;
    step('Store → Installed: Update and one Remove on Parley\'s row', py > 0 && onRow(sdk.t('android.action.update')) === 1 && onRow(sdk.t('store.remove')) === 1,
      `update ${onRow(sdk.t('android.action.update'))} remove ${onRow(sdk.t('store.remove'))}`);
    // ws235: lord-droid-wm's English Comment= isn't shown: the catalog's summary, else LordOS's own line
    step('Store → Installed: the summary, or the entry\'s line in the person\'s language', !!shownText('Parley, a made-up app')
      && !!shownText(sdk.t('android.app.comment', { pkg: 'org.example.stuck' })) && (sdk.locale.get().lang === 'en' || !shownText('Android app (org.example.stuck)')));
    step('the firewall row is named', sdk.t('monitor.comp.androidStore') !== 'monitor.comp.androidStore');
    await shot('all-installed');
    // ws235: a removal that fails says why under its row (it used to end with nothing on screen)
    {
      const sy = (() => { const p = allText('Stuck').map(box).find(Boolean); return p ? p[1] + p[3] / 2 : -1; })();
      const rmS = allText(sdk.t('store.remove')).find((id) => { const b = box(id); return Math.abs(b[1] + b[3] / 2 - sy) < 24; });
      if (rmS) await press(rmS);
      const yesS = allText(sdk.t('store.remove')).find((id) => { const b = box(id); return b[1] > sy + 12; });
      if (yesS) await press(yesS);
      for (let i = 0; i < 30 && A.state.get().jobs['org.example.stuck']; i++) await sleep(250);
      await sleep(800);
      step('Store → Installed: a failed removal says why under its row', calls.some((c) => c[0] === 'remove' && c[1] === 'org.example.stuck' && c[2] === true)
        && !!shownText(sdk.t('android.err.removeFailed', { name: 'Stuck', code: 'android.removeFailed' })));
      await shot('remove-failed');
      A.clearMsg();
    }

    // the section's Installed: Parley's update and Remove (asked first)
    await openStore({ page: 'src:android', sub: 'installed' });
    step('Installed: the rows', !!shownText('Parley') && !!shownText('Jotter'));
    step('Installed: its version and the update', !!shownText(`${sdk.t('store.version', { version: '1.10' })} · ${sdk.t('android.store.updateAvailable', { name: '1.11' })}`));
    await shot('installed');
    const pb = allText('Parley').map(box).find(Boolean);
    const rm = pb && allText(sdk.t('store.remove')).find((id) => { const b = box(id); return Math.abs(b[1] + b[3] / 2 - (pb[1] + pb[3] / 2)) < 24; });
    if (rm) await press(rm);
    step('Remove asks first', !!shownText(sdk.t('store.removeAsk', { name: 'Parley' })) && !calls.some((c) => c[0] === 'remove' && c[1] === 'org.example.parley'), `pb ${pb} rm ${rm && box(rm)} all ${allText(sdk.t('store.remove')).map((i) => box(i).map(Math.round)).join(' / ')}`);
    const yes = allText(sdk.t('store.remove')).pop();
    if (yes) await press(yes);
    step('Remove: the native call ran inside the click', calls.some((c) => c[0] === 'remove' && c[1] === 'org.example.parley' && c[2] === true));
    for (let i = 0; i < 30 && A.state.get().jobs['org.example.parley']; i++) await sleep(250);
    await sleep(600);
    step('Remove: gone from the record', !A.state.get().record['org.example.parley']);
    // ws235 ghost row: its launcher entry is still there (nothing takes it away in this scene), but the rows go at once
    step('Remove: its row leaves the section\'s Installed', !shownText('Parley') && A.state.get().gone.some((g) => g.pkg === 'org.example.parley'));
    await openStore({ page: 'installed', filter: 'android' });
    step('Remove: and Store → Installed, with the done line above the list', !shownText('Parley') && !!shownText('Stuck')
      && !!shownText(sdk.t('android.done.removed', { name: 'Parley', code: '' })));
    await shot('after-remove');

    // the section's Settings: the two repositories, each with its switch
    await openStore({ page: 'src:android', sub: 'settings' });
    step('Settings: F-Droid and IzzyOnDroid', !!shownText('F-Droid') && !!shownText('IzzyOnDroid'));
    step('Settings: the commercial origin\'s switch', !!shownText(sdk.t('android.origin.commercial')) && !!shownStart(sdk.t('android.store.repoHint.commercial').slice(0, 20)));
    await shot('settings');
    A.setRepo('izzyondroid', false);
    await sleep(400);
    step('a repository off: its apps leave the catalog', !A.state.get().list.some((a) => a.repo === 'izzyondroid' && a.id === 'org.example.adsy'));
    A.setRepo('izzyondroid', true);
    A.setRepo('commercial', false);
    await sleep(400);
    step('the commercial origin off: its apps leave the catalog', !A.state.get().list.some((a) => a.repo === 'commercial'));
    A.setRepo('commercial', true);

    // ws237: another language brings the catalog's texts in it (the categories stayed Spanish in an Arabic Store)
    const other = rtl ? 'en' : 'es';
    sdk.setLanguage(other);
    for (let i = 0; i < 24 && A.state.get().names.Multimedia !== `Multimedia (${other})`; i++) await sleep(250);
    step('another language: the catalog read again in it', A.state.get().names.Multimedia === `Multimedia (${other})`, A.state.get().names.Multimedia);

    // S-2 (2026-12-13): an id typed 30 ms apart in the section's search keeps every character, and no key waits for the
    // list: the key's own turn draws only the field (SearchField's defer); the list comes once the keys pause, in a
    // transition (with the list in a transition per key, 4 runs of 9 had one key turn commit it, 139–169 nodes)
    await openStore({ page: 'src:android' });
    const field = shownText(sdk.t('store.search.in.android'));
    step('search: the section\'s field', !!field);
    if (field) {
      await press(field);
      let ops = 0;
      const counted = ['createNode', 'appendChild', 'insertBefore', 'removeChild', 'destroy'].map((name) => {
        const real = lord[name];
        lord[name] = (...a) => { ops++; return real(...a); };
        return () => { lord[name] = real; };
      });
      const word = 'org.example.jotter';
      const perKey = [];
      for (const ch of word) {
        const before = ops, t0 = performance.now();
        globalThis.__lordKey(30, 1, ch, ch, ch, 0);
        await null; await null;                      // the key's own update is flushed in a microtask before this goes on
        globalThis.__lordKey(30, 0, ch, ch, ch, 0);
        perKey.push(`${ops - before}/${Math.round(performance.now() - t0)}ms`);
        await sleep(30);
      }
      counted.forEach((undo) => undo());
      await sleep(1500);
      step(`search: ${word.length} characters 30 ms apart, every one in the field`, !!shownText(word));
      step('search: no key waits for the list (its nodes come after the key)', Math.max(...perKey.map((x) => parseInt(x, 10))) <= 12, `nodes/time per key ${perKey.join(',')}`);
      step('search: then the list is the search\'s', !!shownText('Jotter') && !shownText('Melody'));
      await shot('search-typed');
    }

    // C-1 (2026-12-14): lord-droid-wm saw the launched app close as it opened (the state file's launch_failed=). An older
    // one (before this launch) is not about it; one for this launch makes the loading window say the app closed as it
    // opened, with Try Again, within a couple of the watcher's ticks
    const loadingOf = (pkg) => sdk.windows.get().find((w) => w.app === 'androidstart' && w.args?.pkg === pkg);
    globalThis.__sceneLaunchFailed = { pkg: 'org.example.stuck', at: Math.floor(Date.now() / 1000) - 30 };
    const t0 = Date.now();
    const launchedOk = sdk.launchApp('desktop:waydroid.org.example.stuck');
    await sleep(2500);
    step('launch_failed: an older one is not about this launch', launchedOk === true && !loadingOf('org.example.stuck')?.args?.launchFailed);
    // the app's window for 30 ms (VLC, QA ws248): not shown, the loading window stays and the launch goes on
    const lw0 = loadingOf('org.example.stuck');
    // as sdk/wayland.js maps a Linux window (a surface that doesn't exist: nothing to draw), then closed 30 ms later
    const brief = sdk.wm.open('linux', { instance: '999999', frame: { x: 200, y: 200, w: 300, h: 200 }, args: { surface: 999999, appId: 'waydroid.org.example.stuck' } });
    await sleep(30);
    sdk.wm.close(brief || 'linux#999999', true);
    await sleep(1500);
    step('a window of 30 ms is not the app shown: the loading window stays', !!lw0 && !!loadingOf('org.example.stuck') && loadingOf('org.example.stuck').id === lw0.id);
    globalThis.__sceneLaunchFailed = { pkg: 'org.example.other', at: Math.floor(Date.now() / 1000) };
    await sleep(1500);
    step('launch_failed: another app\'s is not about this one', !loadingOf('org.example.stuck')?.args?.launchFailed);
    globalThis.__sceneLaunchFailed = { pkg: 'org.example.stuck', at: Math.floor(Date.now() / 1000) };
    let lw = null;
    for (let i = 0; i < 16 && !(lw = loadingOf('org.example.stuck'))?.args?.launchFailed; i++) await sleep(250);
    step('launch_failed: the loading window says it failed, closed as it opened', !!lw && lw.args.launchFailed === true && lw.args.launchClosed === true,
      `after ${Date.now() - t0} ms`);
    await sleep(600);
    step('launch_failed: "the app didn\'t open", its hint and Try Again', !!shownText(sdk.t('shell.android.appNotOpened'))
      && !!shownText(sdk.t('shell.android.appClosedHint')) && !!shownText(sdk.t('shell.android.retry')));
    await shot('launch-failed');
    globalThis.__sceneLaunchFailed = null;
    if (lw) sdk.wm.close(lw.id, true);

    log('done');
  })();
})();
