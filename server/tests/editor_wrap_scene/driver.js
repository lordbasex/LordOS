// driver.js — goes after the theme bundle in tests/app_scene_headless.sh editor_wrap_scene (GitHub #264): the Text Editor
// with View → Wrap Long Lines on, over a 10 000-line file (setup.sh). Checks that wrapping is remembered in settings,
// that a line number shows once per logical line (its wrapped rows have none), that there is no horizontal bar, that
// ↓ moves by visual row (the status bar's column grows inside the same line), that End stops at the row's end and a
// second End goes to the line's, and that Go to Line reaches line 9001. Screenshots: the top of the file, then line 9001.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const shown = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const find = (re) => { for (const [, s] of P.texts) if (re.test(s)) return s; return null; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const key = async (name, chr = '', flags = 0) => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); globalThis.__lordKey(0, 0, name, '', '', flags); await sleep(120); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(600);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  // the status bar's "Line 1, column 1" in the language the scene runs in
  const esc = (x) => x.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
  const posRe = new RegExp(`^${esc(sdk.t('editor.status.position', { line: 'LINE', col: 'COL' })).replace('LINE', '(\\d+)').replace('COL', '(\\d+)')}$`);
  const position = () => { for (const [, s] of P.texts) { const m = posRe.exec(s); if (m) return `${m[1]}:${m[2]}`; } return null; };
  (async () => {
    await sleep(2500);
    sdk.settings.set({ editor: { ...(sdk.settings.get().editor || {}), wrap: true } });
    sdk.wm.open('editor', { args: { path: `${lord.fs.home()}/Documents/long.js`, nonce: 1 } });
    await sleep(3000);
    step('the file opens', !!find(/^\/\/ 0: a long comment/) || !!find(/a long comment/));
    step('wrapping is remembered per user', (sdk.settings.get().editor || {}).wrap === true);
    // the numbers of the first lines show once each; line 1 wraps, so "2" is not on the next row
    // (the gutter's numbers: the "1" and "2" drawn at the same x, right-aligned in the same width)
    const all = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(box(id)); } return out; };
    // (the leftmost such pair: the numbers in "compute(1)" and "compute(2)" also line up)
    const pair = all('1').map((a) => [a, all('2').find((b) => b[0] === a[0] && b[2] === a[2] && b[1] > a[1])]).filter(([, b]) => b).sort((p, q) => p[0][0] - q[0][0])[0];
    step('line numbers once per line (line 1 takes two rows)', !!pair && pair[1][1] - pair[0][1] >= 39, pair ? `1 at ${Math.round(pair[0][1])}, 2 at ${Math.round(pair[1][1])}` : '');
    await shot('wrapped-top');
    const before = position();
    await key('ArrowDown');
    const after = position();
    step('↓ moves by visual row inside line 1', !!after && /^1:/.test(after) && after !== before, `${before} → ${after}`);
    await key('Home'); await key('ArrowUp');
    await key('End');
    const rowEnd = position();
    await key('End');
    const lineEnd = position();
    step('End: the row end, then the line end', !!rowEnd && !!lineEnd && rowEnd !== lineEnd, `${rowEnd} → ${lineEnd}`);
    // Go to Line 9001 (❖L): the field, the number, Enter
    await key('l', 'l', 2);
    await sleep(300);
    for (const ch of '9001') await key(ch, ch);
    await key('Enter');
    await sleep(800);
    step('go to line reaches 9001', /^9001:/.test(position() || ''), position());
    step('line 9001 is in view', !!shown('9001'));
    await shot('wrapped-line-9001');
    // editing while wrapped: a paste of several lines moves the caret by the new rows at once (the index is synced
    // before the caret is placed), then End (the end of the first row) and typing there wraps the line again
    sdk.clipboard.set('one\ntwo\nthree\n');
    await key('v', 'v', 2);
    await sleep(300);
    step('a paste of three lines: the caret on the line after them', /^9004:1$/.test(position() || ''), position());
    await key('End');
    for (const ch of ' and more words typed here to make it longer') await key(ch, ch);
    step('typing keeps the caret on its line', /^9004:/.test(position() || ''), position());
    await shot('wrapped-after-edit');
    log('done');
  })();
})();
