// pre.js — goes before the theme bundle in tests/app_scene_headless.sh android_store_scene (a test tool, never shipped):
// keeps which text each node shows and where each node hangs, so driver.js can find what is on screen; Android stands
// running (lord.android.state), and lord.android.store is made up here with the contract's shapes (2026-12-08), so the
// real source (sdk/androidstore.js: its pump over take(), the asset cache, the catalog's rules) runs over it:
//   - a catalog of both repositories: Melody in F-Droid and in IzzyOnDroid (one card, F-Droid's), Armada with ARM code
//     only (never installable here), Adsy with anti-features, Vulnr with a known vulnerability, Parley installed with an
//     update, Jotter to install, Waypoint whose install was started before the Store opened (it stays at 42 %);
//   - Stuck is installed (a launcher entry and the Store's record) but its removal fails (android.removeFailed);
//   - install() and remove() refuse (0, android.notPerson) unless globalThis.__sceneClick is set: the driver sets it only
//     around its own pointer events, as lord-server allows them only during a real person's input dispatch;
//   - every job answers through take() a few events later; assets are the PNGs setup.sh put in the store cache;
//   - "Comerciales" (C8): a made-up signed list's rows: Courier (a vendor, a trademark owner, push needs Google services, a
//     rule's latest version) and Tidewater (a fixed URL, no trademark owner); its repository row is on;
//   - an app in F-Droid and in the commercial list, installed from one, shows "Installed from <the other>" and Open under
//     the other's chip: Ferry came from the commercial list (F-Droid has a newer code), Harbor from F-Droid (the commercial
//     row says there is an update).
(function () {
  // lord-server gives a destroyed node's id to the next node made, and lord.destroy takes a subtree whose nodes never
  // say so: each id has a generation (bumped when it is made again), and a parent link counts only while both ends are
  // still the generation it was made with (driver.js: P.parentOf)
  const texts = new Map(), parent = new Map(), gen = new Map();
  const g = (id) => gen.get(id) || 0;
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  const realCreate = lord.createNode;
  lord.createNode = (...a) => { const id = realCreate(...a); gen.set(id, g(id) + 1); texts.delete(id); parent.delete(id); return id; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, [p, g(p), g(c)]));
  wrap('insertBefore', (p, c) => parent.set(c, [p, g(p), g(c)]));
  wrap('removeChild', (p, c) => parent.delete(c));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  const parentOf = (c) => { const e = parent.get(c); return e && e[1] === g(e[0]) && e[2] === g(c) ? e[0] : undefined; };
  globalThis.__appScene = { texts, parent: { get: parentOf, has: (c) => parentOf(c) !== undefined, entries: () => [...parent.keys()].map((c) => [c, parentOf(c)]).filter((x) => x[1] !== undefined) } };
  const home = lord.fs.home();
  const cache = `${home}/.local/share/lordos/android/store/cache`;
  const pic = { 'org.example.melody': 'org.example.melody', 'org.example.parley': 'org.example.parley', 'org.example.jotter': 'org.example.jotter',
    'org.example.waypoint': 'org.example.waypoint', 'org.example.adsy': 'org.example.clipper', 'org.example.vulnr': 'org.example.catalog',
    'org.example.courier': 'org.example.melody' };
  const V = (code, o = {}) => ({ code, name: `1.${code}`, minSdk: 24, targetSdk: 35, abis: [], size: 4200000 + code * 1000, added: 1765000000000, anti: [], beta: false,
    permissions: ['android.permission.INTERNET'], ...o });
  const row = (repo, id, name, cats, versions, o = {}) => ({ repo, id, name, summary: `${name}, a made-up app`, icon: true, categories: cats, license: 'GPL-3.0-or-later',
    author: 'Example Developers', added: 1700000000000, updated: 1765000000000, source: `https://example.org/${name.toLowerCase()}`, web: '', versions, ...o });
  const catalog = [
    row('izzyondroid', 'org.example.melody', 'Melody', ['Multimedia'], [V(7)]),
    row('fdroid', 'org.example.melody', 'Melody', ['Multimedia'], [V(7)], { updated: 1765100000000 }),
    row('fdroid', 'org.example.armada', 'Armada', ['Games'], [V(3, { abis: ['arm64-v8a', 'armeabi-v7a'] })]),
    row('izzyondroid', 'org.example.adsy', 'Adsy', ['Connectivity'], [V(5, { anti: ['Ads', 'Tracking', 'NonFreeNet'],
      permissions: ['android.permission.INTERNET', 'android.permission.CAMERA', 'android.permission.ACCESS_FINE_LOCATION', 'android.permission.WAKE_LOCK', 'android.permission.VIBRATE'] })]),
    row('fdroid', 'org.example.vulnr', 'Vulnr', ['Connectivity'], [V(2, { anti: ['KnownVuln'] })]),
    row('fdroid', 'org.example.parley', 'Parley', ['Connectivity'], [V(12, { beta: true }), V(11), V(10)]),
    row('fdroid', 'org.example.jotter', 'Jotter', ['Writing'], [V(4)]),
    // Offline: its install waits for Android, which the person stopped (ws237): android.notRunning
    row('fdroid', 'org.example.offline', 'Offline', ['Writing'], [V(6)]),
    row('fdroid', 'org.example.waypoint', 'Waypoint', ['Navigation'], [V(9)]),
    { repo: 'commercial', id: 'org.example.courier', name: 'Courier', summary: 'Courier, a made-up messenger', icon: true, categories: [], license: '',
      author: 'Courier Labs, Inc.', added: 0, updated: 1765100000000, source: '', web: '', versions: [],
      commercial: { vendor: 'Courier Labs, Inc.', trademark: 'Courier Foundation', host: 'updates.courier.example', gms: 'push', gmsReason: 'push',
        fixed: false, latest: '8.37.3', update: false, installedSha: '', installedHost: '' } },
    { repo: 'commercial', id: 'org.example.tidewater', name: 'Tidewater', summary: 'Tidewater, a made-up remote desktop', icon: false, categories: [], license: '',
      author: 'Tidewater GmbH', added: 0, updated: 1765100000000, source: '', web: '', versions: [],
      commercial: { vendor: 'Tidewater GmbH', trademark: '', host: 'dl.tidewater.example', gms: 'none', gmsReason: '',
        fixed: true, latest: '', update: false, installedSha: '', installedHost: '' } },
  ];
  const comm = (id, name, update) => ({ repo: 'commercial', id, name, summary: `${name}, a made-up vendor app`, icon: false, categories: [], license: '',
    author: `${name} Ltd`, added: 0, updated: 1765100000000, source: '', web: '', versions: [],
    commercial: { vendor: `${name} Ltd`, trademark: '', host: `dl.${name.toLowerCase()}.example`, gms: 'none', gmsReason: '',
      fixed: false, latest: '2.0', update, installedSha: '', installedHost: '' } });
  catalog.push(row('fdroid', 'org.example.ferry', 'Ferry', ['Navigation'], [V(30)]), comm('org.example.ferry', 'Ferry', false),
    row('fdroid', 'org.example.harbor', 'Harbor', ['Navigation'], [V(8)]), comm('org.example.harbor', 'Harbor', true));
  const installed = { 'org.example.parley': { versionCode: 10, repo: 'fdroid', at: 1765000000000 },
    'org.example.ferry': { versionCode: 20, repo: 'commercial', at: 1765000000000 },
    'org.example.harbor': { versionCode: 8, repo: 'fdroid', at: 1765000000000 },
    'org.example.stuck': { versionCode: 3, repo: 'fdroid', at: 1765000000000 } };
  const repos = [{ id: 'fdroid', name: 'F-Droid', on: true, updated: 1765100000000, apps: 6, error: '' },
    { id: 'izzyondroid', name: 'IzzyOnDroid', on: true, updated: 1765100000000, apps: 2, error: '' },
    { id: 'commercial', name: 'Vendor apps', on: true, updated: 1765100000000, apps: 2, error: '', expired: false }];
  let next = 100, last = '', refreshing = 0, cacheRead = false, loadQueued = false;
  // the session's language as lord-server knows it (lord.text.setLanguage), and the one the catalog was read in
  let uiLang = '', catLang = '', firstLang = '', langQueued = false;
  if (lord.text && typeof lord.text.setLanguage === 'function') {
    const realSet = lord.text.setLanguage;
    lord.text.setLanguage = (l) => { uiLang = String(l); if (!firstLang) { firstLang = catLang = uiLang; } return realSet(l); };
  }
  const out = [{ job: 99, kind: 'install', pkg: 'org.example.waypoint', repo: 'fdroid', state: 'progress', phase: 'download', pct: 42 }];
  const later = [];       // [takes left, event]
  const queue = (n, ev) => later.push([n, ev]);
  const person = () => globalThis.__sceneClick === true;
  const calls = globalThis.__androidStoreCalls = [];
  lord.android = { ...(lord.android || {}),
    // running: the driver stops and starts it (globalThis.__sceneAndroidOff) for the ws240 stale-message step
    // launchFailed: the state file's launch_failed= as lord.android.state() gives it; the driver sets it (C-1)
    state: () => ({ installed: true, images: true, running: !globalThis.__sceneAndroidOff, frozen: false, ready: !globalThis.__sceneAndroidOff, memoryMiB: 900, tasks: 1,
      launchFailed: globalThis.__sceneLaunchFailed || null }),
    store: {
      available: () => true,
      device: () => ({ arch: 'x86_64', sdk: 36 }),
      repos: () => repos.map((r) => ({ ...r })),
      setRepo: (id, on) => { calls.push(['setRepo', id, on]); const r = repos.find((x) => x.id === id); if (!r) return false; r.on = !!on; return true; },
      // the contract: 0 (and no error) while a refresh already runs
      refresh: (updates) => {
        calls.push(['refresh', !!updates]);
        if (refreshing) { last = ''; return 0; }
        const job = refreshing = ++next;
        queue(4, { job, kind: 'refresh', state: 'done' });
        later.push([4, { apply: () => { refreshing = 0; } }]);
        return job;
      },
      // as lord-server: the first catalog() only queues the read of its cache and answers [] (ws237 e2e: the Store
      // showed nothing after login); the "load" event says the rows are there
      catalog: () => {
        // another language (lord.text.setLanguage): as lord-server, the old rows now and a load of the new texts queued
        if (cacheRead && uiLang !== catLang && !langQueued) {
          langQueued = true;
          const job = ++next, to = uiLang;
          queue(3, { job, kind: 'load', state: 'done' });
          later.push([3, { apply: () => { catLang = to; langQueued = false; } }]);
        }
        if (!cacheRead) {
          globalThis.__androidStoreEmptyFirst = true;
          // slower than the day's refresh the Store starts (its end alone never showed the rows)
          if (!loadQueued) { loadQueued = true; const job = ++next; queue(8, { job, kind: 'load', state: 'done' }); later.push([8, { apply: () => { cacheRead = true; } }]); }
          return [];
        }
        const on = new Set(repos.filter((r) => r.on).map((r) => r.id));
        return catalog.filter((r) => on.has(r.repo)).map((r) => JSON.parse(JSON.stringify(r)));
      },
      categories: () => (cacheRead ? { Multimedia: catLang === firstLang ? 'Multimedia' : `Multimedia (${catLang})`, Games: 'Games', Connectivity: 'Connectivity', Writing: 'Writing', Navigation: 'Navigation' } : {}),
      description: (repo, pkg) => (pkg === 'org.example.adsy' ? 'Adsy shows what is near you.\n\n• Maps of the street\n• A camera view\n\nIt is made up for a test.' : ''),
      screenshots: (repo, pkg) => (pkg === 'org.example.adsy' ? 2 : 0),
      asset: (repo, pkg, kind, n) => {
        const job = ++next;
        const f = pic[pkg];
        queue(1, f ? { job, kind: 'asset', repo, pkg, state: 'done', file: `${cache}/${kind === 'shot' ? (n ? 'org.example.melody' : 'org.example.waypoint') : f}.png` }
          : { job, kind: 'asset', repo, pkg, state: 'failed', error: 'android.hash' });
        return job;
      },
      install: (repo, pkg, code) => {
        calls.push(['install', repo, pkg, code, person()]);
        if (!person()) { last = 'android.notPerson'; return 0; }
        const job = ++next;
        const ev = (o) => ({ job, kind: 'install', pkg, repo, ...o });
        if (pkg === 'org.example.offline') {
          [[2, { state: 'progress', phase: 'download', pct: 50 }], [4, { state: 'progress', phase: 'waiting' }]].forEach(([n, o]) => queue(n, ev(o)));
          queue(8, ev({ state: 'failed', error: 'android.notRunning' }));
          return job;
        }
        [[2, { state: 'progress', phase: 'download', pct: 30 }], [5, { state: 'progress', phase: 'download', pct: 80 }], [8, { state: 'progress', phase: 'verify' }],
          [11, { state: 'progress', phase: 'waiting' }], [14, { state: 'progress', phase: 'install' }]].forEach(([n, o]) => queue(n, ev(o)));
        queue(20, ev({ state: 'done' }));
        later.push([20, { apply: () => { installed[pkg] = { versionCode: code, repo, at: Date.now() }; } }]);
        return job;
      },
      remove: (pkg) => {
        calls.push(['remove', pkg, person()]);
        if (!person()) { last = 'android.notPerson'; return 0; }
        const job = ++next;
        queue(2, { job, kind: 'remove', pkg, state: 'progress', phase: 'remove' });
        // Stuck: Android says no (ws235: a failed removal must say why on Store → Installed)
        if (pkg === 'org.example.stuck') { queue(6, { job, kind: 'remove', pkg, state: 'failed', error: 'android.removeFailed' }); return job; }
        queue(6, { job, kind: 'remove', pkg, state: 'done' });
        later.push([6, { apply: () => { delete installed[pkg]; } }]);
        return job;
      },
      installed: () => JSON.parse(JSON.stringify(installed)),
      lastError: () => last,
      take: () => {
        const ev = out.splice(0);
        for (const it of later) it[0]--;
        for (let i = 0; i < later.length;) {
          if (later[i][0] <= 0) { const e = later.splice(i, 1)[0][1]; if (e.apply) e.apply(); else ev.push(e); } else i++;
        }
        return ev;
      },
    },
  };
})();
