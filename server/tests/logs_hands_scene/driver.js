// driver.js — goes after the theme bundle in tests/app_scene_headless.sh logs_hands_scene: Logs opened on "Alma - Hands"
// (docs/HANDS.md "The audit trail") over the 6000 made-up records of setup.sh, read by the real natives from the real
// store. Checks: the records load (the looks, the actions, the control record and the old log's lines), only the rows
// in sight are drawn, a search and a filter narrow them and the counters follow, a record's detail shows its fields and
// the agent's stated reason marked as such, typed text that was recorded shows, and the natives answer the person.
// Screenshots: the whole trail, a search, a refusal's detail.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const nodesOf = (test) => { const out = []; for (const [raw, s] of P.texts) if (test(s)) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const shown = (label) => nodesOf((s) => s === label)[0] || null;
  const find = (re) => { for (const [raw, s] of P.texts) if (re.test(s)) { const id = P.parent.get(raw); if (id && box(id)) return s; } return null; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const click = async (id) => { const l = id && box(id); if (!l) return false; const p = [l[0] + l[2] / 2, l[1] + l[3] / 2]; ev('move', id, ...p); ev('down', id, ...p); ev('up', id, ...p); await sleep(700); return true; };
  const key = async (name, chr = '') => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await sleep(60); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(600);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const t = sdk.t;
  const countText = (k) => t('logs.count', { count: k, n: sdk.formatNumber(k, 0) });
  (async () => {
    await sleep(2500);
    const info = sdk.handsAuditInfo();
    step('the store answers the person', !!info && info.ready === true && info.schema === 1 && info.inputs === false && info.days === 30, info ? `seq ${info.lastSeq}, ${info.bytes.actions + info.bytes.reads} bytes` : '');
    sdk.wm.open('logs', { new: true, args: { source: 'hands' } });
    await sleep(3000);
    step('Logs opens on Alma - Hands', !!shown(t('logs.src.hands')) && !!shown(t('logs.hands.col.target')));
    await click(shown(t('logs.range.all')));
    await sleep(4000);
    const total = 2 + 6000 + 1 + 2;
    step('every record is there: looks, actions, the control record and the old log', !!shown(countText(total)), find(/entries|entr/) || '');
    const drawn = nodesOf((s) => s === 'read' || s === 'screenshot' || s === 'pointer left_click' || s === 'type').length;
    step('only the rows in sight are drawn', drawn > 3 && drawn < 80, `${drawn} rows of ${total}`);
    step('refusals are counted', !!shown(t('logs.hands.refusedN', { n: sdk.formatNumber(80, 0) })));
    await shot('trail');
    // without the looks
    await click(shown(t('logs.hands.reads')));
    await sleep(2500);
    step('without the looks', !!shown(countText(total - 4000)));
    // a search: a control's name
    const field = nodesOf((s) => s === t('logs.hands.search'))[0];
    await click(field);
    for (const ch of 'delete everything') await key(ch === ' ' ? 'Space' : ch, ch);
    await sleep(1500);
    step('a search by a control\'s name', !!shown(countText(60)) && !!nodesOf((x) => x === 'refused: policy').length, find(/^\d+ entr/) || '');
    await shot('search');
    // the first of them: its detail
    await click(nodesOf((s) => s === 'refused: policy')[0]);
    step('a record\'s detail: the result and what the agent was told', !!shown(t('logs.hands.d.told')) && !!find(/^Refused \(policy\)/) && !!shown(t('logs.hands.d.control')));
    await shot('refusal-detail');
    // a typed text that was recorded, and the reason the agent stated
    await click(shown(t('logs.hands.clearFilters')));
    await click(nodesOf((x) => x === t('logs.hands.search'))[0]);
    for (const ch of 'shopping') await key(ch, ch);
    await sleep(1500);
    await click(nodesOf((s) => s === 'type')[0]);
    step('the stated reason, marked as the agent\'s', !!shown('write the shopping list') && !!shown(t('logs.hands.d.whyNote')));
    step('typed text that was recorded', !!find(/^milk, bread/));
    // the whole view is out of an agent's reach
    const frame = shown(t('logs.hands.col.target'));
    let never = false;
    for (let id = frame, d = 0; id && d < 60; id = P.parent.get(id), d++) if (P.never && P.never.has(id)) never = true;
    step('the view is marked never for agents', never);
    let rowNever = false;
    for (let id = shown(t('logs.src.hands')), d = 0; id && d < 60; id = P.parent.get(id), d++) if (P.never && P.never.has(id)) rowNever = true;
    step('and so is its row in the sidebar', rowNever);
    // Export asks first (format, the system's lines), and its sheet is never an agent's either
    await click(shown(t('logs.hands.exportBtn')));
    const sheet = shown(t('logs.hands.exp.system'));
    let sheetNever = false;
    for (let id = sheet, d = 0; id && d < 60; id = P.parent.get(id), d++) if (P.never && P.never.has(id)) sheetNever = true;
    step('Export asks for the format and the system\'s lines, in a sheet no agent answers', !!sheet && !!shown(t('logs.hands.exp.jsonl')) && sheetNever);
    await shot('export');
    log('done');
  })();
})();
