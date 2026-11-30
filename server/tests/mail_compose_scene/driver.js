// driver.js — goes after the theme bundle in tests/app_scene_headless.sh mail_compose_scene (Mail roadmap stage 2), over the
// made-up lord-maild of mail_window_scene/pre.js (pre.js here is a link to it). Screenshots: a reply in the rich text
// editor (bold, a color, a list, the signature, the quote; From with the label and address), the From pop-up, the
// schedule send sheet, the countdown of Undo send, the Scheduled folder, Settings → Signatures, Templates and Spelling &
// languages. Lines start with "APP-SCENE"; nothing real is read or sent.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const textId = (label, last) => { const l = textIds(label); return l.length ? l[last ? l.length - 1 : 0] : null; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  const key = async (name, chr = '', flags = 0) => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); globalThis.__lordKey(0, 0, name, '', '', flags); await sleep(60); };
  const type = async (s) => { for (const ch of s) await key(ch === ' ' ? 'space' : ch, ch); };
  const tm = (k, v) => sdk.t(`mail.${k}`, v);
  const has = (re) => [...P.texts.values()].some((s) => re.test(s));
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(900);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const win = (pred) => (sdk.windows.get() || []).filter((x) => x.app === 'mail' && (!pred || pred(x))).pop();
  const fit = (w, ww = 1040, hh = 720) => { if (w) { sdk.wm.resize(w.id, ww, hh); sdk.wm.center(w.id); } };
  const reply = { acct: 'w1', kind: 'reply', to: [{ name: 'Nimbus Networks', email: 'team@nimbus.example' }], subject: 'Re: Migration proposal',
    quote: { head: 'On Monday, Nimbus Networks wrote:', text: 'Hello Ana,\nCan we go over the plan tomorrow at 11?\nRegards,\nNimbus', quoted: true },
    inReplyTo: '<m1@nimbus.example>', original: { acct: 'w1', folder: 'INBOX', uid: 1000 } };
  (async () => {
    // lord.spell as an isolated system app has it (the broker's shapes: appMode, no setLanguages), a few known
    // misspellings, so the picture doesn't depend on the machine's dictionaries or the helper
    const es = String(sdk.locale.get().lang || '').startsWith('es');
    const BAD = { recivo: ['recibo', 'recito'], recieve: ['receive', 'relieve'], tomorow: ['tomorrow'] };
    const res = new Map();
    let sid = 0;
    lord.spell = { appMode: true, installed: () => ['en_US', 'es_ES'], defaults: () => [es ? 'es_ES' : 'en_US'], state: () => ({ state: 'ready' }),
      check: (ws) => { const id = ++sid; res.set(id, { ok: true, good: ws.map((w) => (BAD[String(w).toLowerCase()] ? 0 : 1)) }); return id; },
      suggest: (w) => { const id = ++sid; res.set(id, { ok: true, suggestions: BAD[String(w).toLowerCase()] || [] }); return id; },
      take: (id) => { const r = res.get(id) || null; res.delete(id); return r; }, words: () => [], addWord: () => true, removeWord: () => true };
    await sleep(2500);
    sdk.wm.open('mail', { new: true, args: { compose: reply } });
    await sleep(2500);
    fit(win());
    await sleep(1200);
    await type('Hi team,');
    await key('Enter');
    await key('Enter');
    await type('Tomorrow at 11 is ');
    await key('b', '', 2); await type('fine'); await key('b', '', 2);
    await type(' for the call. Points to review:');
    await key('Enter');
    await key('8', '', 3);
    await type('The cut-over window of stage 3');
    await key('Enter');
    await type('Who validates the access');
    step('the rich text: no marks', has(/^fine$/) && !has(/\*\*fine\*\*/));
    step('From: label and address', !!textId('Work', true) && !!textId('ana@work.example', true));
    step('the signature and the quote', has(/Ana Pérez · Work/) && has(/Can we go over the plan/));
    await shot('compose-rich');
    const from = textId('ana@work.example', true);
    if (from) click(from);
    await sleep(700);
    step('the From pop-up lists each account', !!textId('ana@home.example', true));
    await shot('compose-from');
    await key('Escape');
    await sleep(400);
    step('Escape closes the pop-up and opens nothing else', !textId('ana@home.example', true) && !textId(tm('fmt.linkTitle'), true));
    const later = textId(`🕘 ${tm('compose.later')}`, true);
    if (later) click(later);
    await sleep(1500);
    step('the schedule sheet, alone', !!textId(tm('schedule.title'), true) && !!textId(tm('schedule.preset.tomorrowMorning'), true) && !textId(tm('fmt.linkTitle'), true));
    await shot('schedule-sheet');
    const pre = textId(tm('schedule.preset.tomorrowMorning'), true);
    if (pre) click(pre);
    await sleep(2500);
    step('scheduled: in the outbox', globalThis.__mailFake.outbox().some((x) => x.subject === 'Re: Migration proposal'));
    // Undo send: another message, sent, waits with its countdown
    sdk.wm.open('mail', { new: true, args: { compose: { acct: 'h1', to: [{ name: 'Olga Ruiz', email: 'olga@friends.example' }], subject: 'Dinner on Friday' } } });
    await sleep(2500);
    fit(win(), 900, 600);
    await sleep(800);
    await type('See you on Friday at nine!');
    const send = textId(`➤ ${tm('compose.send')}`, true);
    if (send) click(send);
    await sleep(1500);
    step('Undo send: the countdown', has(/^Sending in \d+ seconds?…$/) || !!textId(tm('compose.undo'), true));
    await shot('undo-send');
    const undo = textId(tm('compose.undo'), true);
    if (undo) click(undo);
    await sleep(1000);
    // the Scheduled folder in Mail's window
    sdk.wm.open('mail');
    await sleep(2500);
    fit(win((w) => !w.args?.compose), 1240, 740);
    await sleep(1500);
    const row = textId(tm('folder.scheduled'), true);
    if (row) click(row);
    await sleep(1500);
    step('the Scheduled folder', !!textId(tm('sched.edit'), true));
    await shot('scheduled-folder');
    for (const [sec, probe] of [['signatures', tm('sig.forNew')], ['templates', null], ['spelling', tm('spell.replacements')]]) {
      sdk.wm.open('mail', { new: true, args: { settings: sec } });
      await sleep(2500);
      fit(win(), 1000, 700);
      await sleep(1200);
      step(`Settings → ${sec}`, probe ? !!textId(probe, true) : true);
      await shot(`settings-${sec}`);
    }
    // (0.8.9.6.4) the spell checker in compose: a misspelled word gets its wavy line and its suggestions on a right click,
    // and the status line counts it. (In the isolated Mail the same calls go over the broker, BOP_SPELL.)
    sdk.wm.open('mail', { new: true, args: { compose: { acct: 'h1', to: [{ name: 'Olga Ruiz', email: 'olga@friends.example' }], subject: 'Files' } } });
    await sleep(2500);
    fit(win(), 900, 600);
    await sleep(800);
    // (the stand-in lord.spell is set at the start: see there)
    const typo = es ? 'Mañana recivo los archivos ' : 'I recieve the files tomorow ';
    await type(typo);
    await sleep(2500);
    const cnt = [...P.texts.values()].find((s) => /^● /.test(s));
    step('the status line counts the misspelled words', !!cnt, cnt || 'no count');
    const line = textId(typo, true) || textId(typo.trim(), true);
    if (line) {
      const b = box(line), x = b[0] + (es ? 75 : 30), y = b[1] + b[3] / 2;
      ev('move', line, x, y, 2); ev('down', line, x, y, 2); ev('up', line, x, y, 2); globalThis.__lordEvent('contextmenu', line, x, y, 2);
    }
    await sleep(1500);
    step('a right click on the word offers its suggestions', has(es ? /^recibo$/ : /^receive$/), line ? 'menu' : 'no line');
    await shot('compose-spelling');
    await key('Escape');
    // (0.8.9.6.4) ✨ Create with Lumo for a signature, through an isolated app's lord.writing (stubbed here with the
    // broker's shapes: appMode, ready(), start/peek/take/cancel), so the SDK's app-mode path is the one drawn
    const real = lord.writing;
    let reads = 0;
    lord.writing = { appMode: true, ready: () => 'qwen3-4b', start: (m, a) => (a === 'signature' ? 77 : 0),
      peek: () => ({ state: 'writing', text: 'Ana Pérez' }),
      take: () => (++reads < 3 ? null : { ok: true, content: 'Ana Pérez\nProject Lead · Nimbus Networks\n+54 11 5555 0101 · nimbus.example' }), cancel: () => {} };
    sdk.wm.open('mail', { new: true, args: { settings: 'signatures' } });
    await sleep(2500);
    fit(win(), 1000, 700);
    await sleep(1200);
    const sigRow = textId('Ana Pérez · Work', true) || null;
    if (sigRow) click(sigRow);
    await sleep(600);
    const spark = textId('✨', true);
    if (spark) click(spark);
    await sleep(1200);
    step('the Create with Lumo sheet', !!textId(`✨ ${tm('sig.lumo.title')}`, true));
    // the name comes from the account (Ana Pérez); the role and company typed
    await key('Tab'); await type('Project Lead');
    await key('Tab'); await type('Nimbus Networks');
    const create = textId(tm('sig.lumo.create'), true);
    if (create) click(create);
    await sleep(2500);
    step('Lumo wrote a signature to use', has(/Project Lead · Nimbus Networks/) && !!textId(tm('sig.lumo.use'), true));
    await shot('signature-lumo');
    lord.writing = real;
    log('done');
  })();
})();
