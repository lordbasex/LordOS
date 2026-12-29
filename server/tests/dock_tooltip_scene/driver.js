// driver.js — goes after the theme bundle in tests/app_scene_headless.sh dock_tooltip_scene (a test tool, never shipped):
// a Dock at the bottom filled from side to side: a long name over its first app, and over its last one, is whole on the
// display, and in the middle it is centred on its icon. With the real pointer (build/lord-server-test --test-hooks):
//   SCENE_SERVER=build/lord-server-test SCENE_ARGS=--test-hooks sh tests/app_scene_headless.sh dock_tooltip_scene OUT default es
// Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const home = lord.fs.home();
  let asks = 0, n = 0;
  const ask = async (cmd) => {
    const k = ++asks;
    log(`ask ${k} ${cmd}`);
    for (const end = Date.now() + 15000; Date.now() < end;) {
      let a = null;
      try { a = lord.fs.read(`${home}/.answer-${k}.txt`, 'text'); } catch (e) { /* not yet */ }
      if (typeof a === 'string' && a) return a.trim();
      await sleep(40);
    }
    return 'no answer';
  };
  const shot = async (name) => { n++; step(`shot ${n} ${name}`, await ask(`shot ${n}`) === 'ok'); };
  // the tooltip: a long name drawn above the Dock; its box is the pill, the text's parent
  const tip = () => {
    for (const [raw, v] of P.texts) {
      if (!/^Hoja de cálculo número/.test(v)) continue;
      const b = lord.getLayout(P.parent.get(P.parent.get(raw)));
      if (b && b[2] > 0 && b[1] > lord.screen.height / 2) return { name: v, x0: b[0], x1: b[0] + b[2] };
    }
    return null;
  };
  (async () => {
    try {
      const w = lord.screen.width, h = lord.screen.height;
      await sleep(3000);
      const ids = []; for (let i = 10; i < 41; i++) ids.push(`desktop:long-${i}`);
      sdk.settings.set({ dockPosition: 'bottom', dockPinned: ids, dockAutohide: false, dockIntellihide: false });
      await sleep(1500);
      const over = async (x) => { await ask(`ptr ${x} ${h - 40}`); await sleep(700); return tip(); };
      const at = (t) => (t ? `${t.name}: ${Math.round(t.x0)} to ${Math.round(t.x1)} of ${w}` : 'no name');
      let first = null;                                 // Files and the launcher come first, with short names: the app after them
      for (let x = 24; x < 260 && !first; x += 12) first = await over(x);
      await shot('first');
      step('the first app\'s name is whole on the display', !!first && first.x0 >= 0 && first.x1 <= w, at(first));
      const mid = await over(Math.round(w / 2));
      step('one in the middle is by its icon', !!mid && Math.abs((mid.x0 + mid.x1) / 2 - w / 2) < 60, at(mid));
      let last = null;                                  // the Trash is the last, with a short name: the app beside it
      for (let x = w - 20; x > w - 260 && !last; x -= 12) last = await over(x);
      await shot('last');
      step('the last app\'s name is whole on the display', !!last && last.x0 >= 0 && last.x1 <= w, at(last));
    } catch (e) { log(`error missing (${e && e.message})`); }
    log('done');
  })();
})();
