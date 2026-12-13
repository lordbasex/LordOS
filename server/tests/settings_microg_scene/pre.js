// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_microg_scene (a test tool, never
// shipped): a made-up Android that runs with microG's choice off, a lord-droid that can run microG's switch, and a
// made-up lord.android.store whose microG job is recorded and answered by the driver (QA ws239 M-3: "off" left both apps).
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  globalThis.__appScene = { texts, parent };
  const S = globalThis.__microgScene = { microg: false, calls: [], events: [], installed: {
    'com.google.android.gms': { versionCode: 252432036, repo: 'microg', at: 1 },
    'com.android.vending': { versionCode: 84022636, repo: 'microg', at: 1 } } };
  lord.android = { ...(lord.android || {}),
    state: () => ({ installed: true, images: true, running: true, frozen: false, ready: true, memoryMiB: 900, tasks: 1,
      microg: S.microg, microgSupported: true }),
    store: {
      available: () => true, device: () => ({ arch: 'x86_64', sdk: 36 }), repos: () => [], catalog: () => [], categories: () => [],
      installed: () => S.installed, lastError: () => '', setRepo: () => true, refresh: () => 0,
      microg: (on) => { S.calls.push(on); return 41 + S.calls.length; },
      take: () => { const e = S.events; S.events = []; return e; },
    } };
})();
