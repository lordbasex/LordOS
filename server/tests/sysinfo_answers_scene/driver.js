// driver.js — goes after the theme bundle in tests/app_scene_headless.sh sysinfo_answers_scene: System Information →
// Report → Share on GitHub in the language and mode the scene runs in: the questions as they start, two answered, the
// preview, then narrow. Every label must be drawn whole and inside the window. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const t = sdk.t;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(800);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const nodes = (s) => [...P.texts].filter(([id, x]) => x === s && box(P.parent.get(id))).map(([id]) => P.parent.get(id));
  const press = (id) => { for (const ev of ['down', 'up']) __lordEvent(ev, id, 2, 2, 0); };
  // the i-th node with that text; a segment's text repeats once per question
  const click = async (s, i = 0) => { const l = nodes(s).sort((a, b) => box(a)[1] - box(b)[1]); if (l[i] == null) { log(`no "${s}" missing`); return; } press(l[i]); await sleep(700); };
  const Q = ['speakers', 'headphones', 'microphone', 'camera', 'keyboardLight', 'touchBar', 'wake'].map((q) => `sysinfo.seen.q.${q}`);
  const win = () => (sdk.windows.get() || []).find((x) => x.app === 'sysinfo');
  const fits = (label, keys) => {
    const w = win(), bad = [];
    let seen = 0;
    for (const k of keys) for (const id of nodes(t(k))) {
      const b = box(id), s = t(k);
      seen++;
      if (b[0] < w.x - 0.5 || b[0] + b[2] > w.x + (w.w ?? w.width) + 0.5) bad.push(`${k} out ${b.map(Math.round)}`);
      const need = Math.max(...s.split(/\s+/).map((x) => lord.measureText(x, 12, 400)));
      if (need > b[2] + 1) bad.push(`${k} cut ${Math.round(need)} in ${Math.round(b[2])}`);
    }
    step(`${label}: every label whole and inside`, seen >= keys.length && !bad.length, `${seen} labels; ${bad.join('; ')}`);
  };
  const all = [...Q, 'sysinfo.seen.title', 'sysinfo.seen.yes', 'sysinfo.seen.no', 'sysinfo.seen.untried', 'sysinfo.seen.skip', 'sysinfo.seen.continue', 'sysinfo.share.back'];
  (async () => {
    await sleep(2500);
    for (const x of sdk.windows.get() || []) sdk.wm.close?.(x.id);
    sdk.wm.open('sysinfo');
    await sleep(3000);
    sdk.wm.resize(win().id, 960, 640); sdk.wm.center(win().id);
    await sleep(1000);
    await click(t('sysinfo.tab.report'));
    await click(t('sysinfo.share.button'));
    fits('questions', all);
    await shot('questions');
    await click(t('sysinfo.seen.yes'), 0);
    await click(t('sysinfo.seen.no'), 3);
    await shot('answered');
    await click(t('sysinfo.seen.continue'));
    const w = win(), low = Math.max(...nodes(t('sysinfo.seen.head')).concat(nodes(t(Q[3]))).map((id) => box(id)[1] + box(id)[3]));
    step('the preview has the answers, in sight', nodes(t(Q[0])).length === 1 && nodes(t(Q[3])).length === 1 && !nodes(t(Q[6])).length && low < w.y + (w.h ?? w.height), `${Math.round(low)}`);
    await shot('preview');
    await click(t('sysinfo.share.back'));
    sdk.wm.resize(win().id, 480, 600); sdk.wm.center(win().id);
    await sleep(1500);
    fits('narrow', [...Q, 'sysinfo.seen.yes', 'sysinfo.seen.no', 'sysinfo.seen.untried']);
    await shot('narrow');
    step('nothing was opened', P.seen.opened === 0);
    log('done');
  })().catch((e) => log(`error ${e && e.message} missing`));
})();
