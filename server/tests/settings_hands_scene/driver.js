// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_hands_scene (2026-12-04): Settings →
// Artificial intelligence → Hands: its rows in the section's menu (docs/SETTINGS-MENUS.md) and one short page per row (apps/settings/HandsPage.jsx),
// over a made-up status (pre.js: no agent is connected, the session's own Hands stays off, nothing is confirmed).
// It walks every page (Claude Code, Alma, Other programs, Skills → Installed with its cards, the chosen app's table,
// "View the declaration" and "Export…" into the private home's Downloads, Available, General → Settings and Audit trail), checks that each control is there and asks lord-server for what it asked before (the grant's confirm
// with the levels and "Let Alma use this computer", Stop, Resume, agent motion, the allowed apps, the trail's settings,
// Clear, Open in Logs, Copy, Ask Alma to act…), the menu's words and its side, the links that open a page ("hands",
// "hands/alma", paused, a connected agent), the page remembered while the window is open, a search that opens the page
// with the row, Esc, the narrow window, and that an agent reads none of it at any level. A screenshot of each
// page; run it with every style, dark and light, and in Arabic for right to left. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const tr = (k, v) => sdk.t(k, v);
  const rtl = sdk.direction() === 'rtl';
  const win = () => (sdk.windows.get() || []).find((x) => x.app === 'settings');
  // inside the Settings window (the banner and Alma's panel say some of the same words)
  const inWin = (b) => { const w = win(); return !!w && !!b && b[0] >= w.x - 1 && b[1] >= w.y - 1 && b[0] + b[2] <= w.x + w.w + 1 && b[1] + b[3] <= w.y + w.h + 1; };
  const textIds = (label, anywhere) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); const b = id && box(id); if (b && (anywhere || inWin(b))) out.push(id); } return out; };
  const textId = (label, anywhere) => textIds(label, anywhere)[0] || null;
  const has = (k, v) => !!textId(tr(k, v));
  const hasAny = (k, v) => !!textId(tr(k, v), true);            // also under the window's fold
  // in Settings' own sidebar (its search field, its sections)
  const inSide = (b) => { const w = win(); return !!w && !!b && (rtl ? b[0] >= w.x + w.w - 222 : b[0] + b[2] <= w.x + 222); };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = id && box(id); if (!b) return false; const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); return true; };
  const press = async (label, ms = 350) => { const ok = click(textId(label)); await sleep(ms); return ok; };
  const key = (name, code) => { globalThis.__lordKey(code, 1, name, '', '', 0); globalThis.__lordKey(code, 0, name, '', '', 0); };
  const type = async (s) => { for (const ch of s) { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); await sleep(15); } };
  const up = (id, n) => { let x = id; for (let i = 0; i < n && x; i++) x = P.parent.get(x); return x; };
  // the control at the end of the row a label is in (a switch has no text): the deepest node on the row's trailing side
  const rowEnd = (label) => {
    let row = textId(label);
    for (let i = 0; i < 6 && row; i++, row = P.parent.get(row)) {
      const rb = box(row);
      if (!rb || rb[2] <= 300) continue;
      let best = null, depth = -1;
      const walk = (id, d) => {
        const b = box(id);
        if (b && b[2] >= 24 && b[2] <= 70 && b[3] >= 12 && b[3] <= 40 && (rtl ? b[0] < rb[0] + 90 : b[0] + b[2] > rb[0] + rb[2] - 90) && d > depth) { best = id; depth = d; }
        for (const c of P.kids.get(id) || []) walk(c, d + 1);
      };
      walk(row, 0);
      if (best) return best;
    }
    return null;
  };
  const calls = (name) => P.calls.filter((c) => c[0] === name);
  const last = (name) => calls(name).slice(-1)[0] || null;
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(600);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const claude = { bus: ':1.7', name: 'Claude Code', exe: '/usr/bin/lordos-mcp', kind: 'claude', state: 'granted', actions: 12, level: 'approve', token: true, via: 'program=lordos-mcp parent=claude tty=pts/2', parent: '/usr/bin/claude' };
  const other = { bus: ':1.9', name: 'some-tool', exe: '/usr/local/bin/some-tool', kind: 'other', state: 'granted', actions: 3, level: 'approve', token: false, via: 'program=some-tool parent=bash tty=pts/4', parent: '/usr/bin/bash' };
  const levels = { other: 'approve', claude: 'approve', alma: 'readonly' };
  const base = { hold: false, on: true, idle: true, qa: false, allow: [], clients: [], motion: 'human', events: 0, cursor: 'none', turn: null, grant: null, approve: null, levels,
    persist: { on: true, lockable: true, stored: true, nopassword: false, levels, almaUse: true, pending: null },
    alma: { use: true, level: 'readonly', order: false, steps: 0, max: 12, step: null, result: null, card: null } };
  const tell = async (patch) => { P.fake = { ...(P.fake || base), ...patch }; sdk.handsStatus.set(P.fake); await sleep(350); };
  const open = async (page, ms = 1100) => { sdk.wm.open('settings', { args: { section: 'ai', ...(page ? { page } : {}), nonce: Date.now() + Math.random() } }); await sleep(ms); };
  const close = async () => { const w = win(); if (w) sdk.wm.close(w.id); await sleep(500); };
  const size = async (w, h) => { const s = win(); if (s) { sdk.wm.resize(s.id, w, h); sdk.wm.center(s.id); } await sleep(700); };
  // the page shown: the section's and the row's name in the title bar (the menu says the row's too)
  const LABEL = { claude: 'hands.settings.agentClaude', alma: 'hands.settings.agentAlma', other: 'hands.settings.agentOther', installed: 'settings.menu.skillsInstalled', available: 'settings.menu.skillsAvailable', settings: 'settings.menu.handsSettings', audit: 'hands.settings.auditTitle' };
  const title = (page) => { const w = win(); return textIds(`${tr('settings.section.ai')} · ${tr(LABEL[page])}`).find((id) => { const b = box(id); return b && w && b[1] < w.y + 80; }) || null; };
  const on = (page) => !!title(page);
  // a row of the menu's column, by its label (248 wide, 10 of room at each side)
  const entry = (label) => textIds(label).find((id) => { const r = up(id, 1), b = r && box(r); return b && b[2] >= 225 && b[2] <= 230 && b[3] <= 30; }) || null;
  // the Hands card of "What Alma can do" (Alma's chain of pieces says "Hands" too)
  const handsCard = () => textIds(tr('hands.name')).find((id) => { const b = box(up(id, 2)); return b && b[3] >= 100; }) || null;
  const go = async (label) => { const ok = click(entry(label)); await sleep(500); return ok; };
  // the apps that declare skills, as the page lists them (LordOS's own, by name), and what a skill is called
  const skilled = () => sdk.listApps().filter((a) => a.system && Array.isArray(a.skills) && a.skills.length).map((a) => ({ id: a.id, name: sdk.appName(a) || a.name, skills: a.skills }))
    .sort((x, y) => x.name.localeCompare(y.name));
  const skillName = (k) => { const l = sdk.locale.get().lang; const p = ((k.say[l] || [])[0] || (k.say[l.split('-')[0]] || [])[0] || k.say.en[0]).trim(); const c = [...p][0]; return c.toUpperCase() + p.slice(c.length); };
  // the page's own words, from the first to the last one, past the fold too (beside the two columns, under the title)
  const pageHeight = (page) => { const w = win(); if (!title(page)) return -1; let a = Infinity, z = 0;
    for (const raw of P.texts.keys()) { const id = P.parent.get(raw), b = id && box(id); if (b && b[1] > w.y + 88 && b[1] < w.y + w.h * 4 && (rtl ? b[0] + b[2] < w.x + w.w - 468 && b[0] > w.x : b[0] > w.x + 468 && b[0] < w.x + w.w)) { a = Math.min(a, b[1]); z = Math.max(z, b[1] + b[3]); } }
    return z ? Math.round(z - a) : -1; };
  // what an agent would read of the Settings window, at the highest level too
  const agentReads = (full) => { try { return String(JSON.parse(globalThis.__lordHands('read', JSON.stringify({ window: win().id, open: !!full }))).text || ''); } catch (e) { return `failed: ${e.message}`; } };

  (async () => {
    await sleep(2500);
    P.models = [{ id: sdk.LLM_MODELS[0].id }];
    const modelName = sdk.LLM_MODELS[0].name;
    await tell({});

    // ---- 1. the Hands card opens General → Settings when no agent is connected ----
    await open(null, 2200);
    await size(1180, 800);
    step('the AI page is unchanged: Alma, What Alma can do, Capabilities', has('settings.aiStore.alma.title') && hasAny('settings.aiStore.functions') && hasAny('settings.aiStore.capabilities') && hasAny('settings.aiStore.foot.privacy'));
    click(handsCard());
    await sleep(900);
    step('the Hands card: General → Settings by default', on('settings') && has('hands.settings.toggle'));
    // the column
    {
      const names = Object.values(LABEL);
      step('the menu: the overview first, and Hands\' own group', !!entry(tr('sysinfo.tab.overview')) && has('settings.menu.hands'));
      step('the menu: its seven rows', names.every((k) => !!entry(tr(k))), names.filter((k) => !entry(tr(k))).join(','));
      step('the menu: Claude Code not connected, Alma local, how many apps declare skills, no other count', has('shell.cc.notConnected') && has('hands.nav.local') && !textId('1')
        && skilled().length >= 6 && textIds(sdk.formatNumber(skilled().length, 0)).some((id) => { const b = box(up(id, 1)); return b && b[2] <= 230; }), String(skilled().length));
      const cb = box(up(entry(tr('hands.settings.auditTitle')), 1)), tb = box(title('settings')), sb = box(textId(tr('settings.section.sound')));
      step(`the column is ${rtl ? 'right of the page and left of the sidebar' : 'between the sidebar and the page'}`, !!cb && !!tb && !!sb && (rtl ? cb[0] > tb[0] && cb[0] < sb[0] : cb[0] < tb[0] && cb[0] > sb[0]), `${sb && sb[0]} ${cb && cb[0]} ${tb && tb[0]}`);
      step('the column is 248 wide', !!cb && Math.abs(cb[2] - 228) <= 1, cb ? String(cb[2]) : '');
    }
    // ---- 2. General → Settings: the switch, motion, the apps, what agents type ----
    step('Settings: the switch, agent motion, only these apps, record what agents type', has('hands.settings.toggle') && has('hands.settings.what') && has('hands.settings.motionTitle')
      && has('hands.settings.allowTitle') && has('hands.settings.allowAll') && has('hands.settings.auditInputs') && has('hands.settings.persist'));
    step('Settings: what it can and can never do', hasAny('hands.settings.can') && hasAny('hands.settings.never') && hasAny('hands.settings.stop'));
    step('Settings: not paused, no notice', !has('hands.paused.title'));
    await shot('general-settings');
    P.calls.length = 0;
    await press(tr('hands.settings.motionMachine'));
    step('Settings: Machine is kept in the person\'s settings', (sdk.settings.get().hands || {}).motion === 'machine' && has('hands.settings.motionMachineHint'));
    await press(tr('hands.settings.motionHuman'));
    step('Settings: Human again', (sdk.settings.get().hands || {}).motion === 'human');
    {
      const calc = sdk.listApps().find((a) => a.id === 'calculator');
      const name = calc ? sdk.appName(calc) || calc.name : '';
      await press(name);
      const sv = last('serve');
      step('Settings: an app checked is the allowlist, told to lord-server', JSON.stringify((sdk.settings.get().hands || {}).allow) === '["calculator"]' && !!sv && sv[1] === true && JSON.stringify(sv[2]) === '["calculator"]'
        && has('hands.settings.allowSome', { count: 1 }), JSON.stringify(sv));
      await press(name);
      step('Settings: unchecked, every app again', JSON.stringify((sdk.settings.get().hands || {}).allow) === '[]' && has('hands.settings.allowAll'));
    }
    click(rowEnd(tr('hands.settings.auditInputs')));
    await sleep(350);
    step('Settings: Record what agents type asks auditSet(true, 90, 64)', JSON.stringify(last('auditSet')) === '["auditSet",true,90,64]', JSON.stringify(last('auditSet')));
    click(rowEnd(tr('hands.settings.auditInputs')));
    await sleep(350);
    step('Settings: and off again', JSON.stringify(last('auditSet')) === '["auditSet",false,90,64]');
    // the switch is the grant's: a draft, confirmed with the person's password
    click(rowEnd(tr('hands.settings.toggle')));
    await sleep(400);
    step('Settings: the switch off waits for the password', has('hands.settings.confirmTitle') && !calls('confirm').length && !calls('serve').some((c) => c[1] === false));
    await press(tr('shell.dialog.cancel'));
    step('Settings: Cancel forgets the change', !has('hands.settings.confirmTitle') && !calls('confirm').length);
    click(rowEnd(tr('hands.settings.toggle')));
    await sleep(400);
    await press(tr('contacts.ok'));
    step('Settings: OK asks confirm(off, the levels, Alma)', JSON.stringify(last('confirm')) === '["confirm",false,"approve","approve","readonly",true,false,false]', JSON.stringify(last('confirm')));
    await press(tr('shell.dialog.cancel'));

    // ---- 3. Audit trail ----
    await go(tr('hands.settings.auditTitle'));
    step('Audit trail: its page, how long, how much, Clear, Open in Logs', on('audit') && has('hands.settings.auditHint') && has('hands.settings.auditDays') && has('hands.settings.auditSize')
      && has('hands.settings.auditKeepHint') && has('hands.settings.auditClear') && has('hands.settings.auditOpen') && has('hands.settings.auditUse', { size: sdk.formatBytes(7168) }));
    step('Audit trail: what agents type moved to Settings', !has('hands.settings.auditInputs'));
    await shot('audit-trail');
    await press(tr('hands.settings.auditDaysN', { n: sdk.formatNumber(30, 0) }));
    step('Audit trail: 30 days asks auditSet(false, 30, 64)', JSON.stringify(last('auditSet')) === '["auditSet",false,30,64]', JSON.stringify(last('auditSet')));
    await press(sdk.formatBytes(256 * 1024 * 1024));
    step('Audit trail: 256 MB asks auditSet(false, 30, 256)', JSON.stringify(last('auditSet')) === '["auditSet",false,30,256]', JSON.stringify(last('auditSet')));
    await press(tr('hands.settings.auditClear'), 600);
    step('Audit trail: Clear asks first', !!textId(tr('hands.settings.auditClearTitle'), true) && !calls('auditClear').length);
    click(textId(tr('hands.settings.auditClearOk'), true));
    await sleep(500);
    step('Audit trail: Clear clears', calls('auditClear').length === 1 && !textId(tr('hands.settings.auditClearTitle'), true));
    await press(tr('hands.settings.auditOpen'), 1200);
    {
      const lw = (sdk.windows.get() || []).find((x) => x.app === 'logs');
      step('Audit trail: Open in Logs opens Logs on the trail', !!lw && !!lw.args && lw.args.source === 'hands');
      if (lw) sdk.wm.close(lw.id);
      await sleep(400);
      const s = win(); if (s) sdk.wm.focus(s.id);
      await sleep(300);
    }

    // ---- 4. remembered while the window is open ----
    await go(tr('sysinfo.tab.overview'));
    step('the menu\'s first row goes to the AI page', has('settings.aiStore.alma.title') && !Object.keys(LABEL).some(on));
    click(handsCard());
    await sleep(800);
    step('the Hands card comes back to Audit trail', on('audit'));
    click(textId(tr('settings.section.sound')));
    await sleep(700);
    step('another section: no menu of AI\'s', !has('settings.menu.hands') && !entry(tr('hands.settings.auditTitle')));
    await open('hands');
    step('a link to Hands comes back to Audit trail too', on('audit'));

    // ---- 5. Skills: what the installed apps declare, and what is to come ----
    {
      const apps = skilled();
      const notes = apps.find((a) => a.id === 'notes'), first = apps[0];
      const meta = (a) => `${tr('hands.settings.actions', { count: a.skills.length })} · ${tr('hands.skills.fromLordos')}`;
      const anyText = (part) => [...P.texts.values()].some((x) => x.includes(part));
      await size(1280, 880);
      await go(tr('settings.menu.skillsInstalled'));
      step('Skills → Installed: its page and a card per app that declares skills', on('installed') && has('hands.page.installed') && apps.length >= 6
        && apps.every((a) => textIds(a.name, true).length >= 1 && textIds(a.skills.map(skillName).join(' · '), true).length === 1) && apps.every((a) => textIds(meta(a), true).length >= 1), apps.map((a) => a.id).join(','));
      step('Installed: the first app\'s actions: Action, How Alma does it, Type, Who uses it', hasAny('hands.skills.colAction') && hasAny('hands.skills.colHow') && hasAny('hands.skills.colType') && hasAny('hands.skills.colWho')
        && first.skills.every((k) => textIds(skillName(k), true).length >= 1) && hasAny('hands.skills.howNote'));
      click(textIds(notes.name, true).find((id) => { const b = box(up(id, 2)); return b && b[2] >= 200 && b[2] <= 345; }));
      await sleep(500);
      const how = notes.skills[0].how.replace(/\{t:([A-Za-z0-9_.-]+)\}/g, (m, k) => tr(k));
      step('Installed: a card chosen shows that app: each action, the sentence with the button\'s own name, its type', notes.skills.every((k) => textIds(skillName(k), true).length >= 1)
        && !!textId(how, true) && !how.includes('{t:') && how.includes(tr('notes.new'))
        && textIds(tr('hands.skills.write'), true).length === notes.skills.filter((k) => k.risk === 'write').length && textIds(tr('hands.skills.read'), true).length === notes.skills.filter((k) => k.risk === 'read').length
        && textIds(tr('hands.settings.agentAlma'), true).length >= notes.skills.length, how);
      step('Installed: nothing that edits, imports or switches a skill', hasAny('hands.skills.view') && hasAny('hands.skills.export') && !anyText('"app": "notes"'));
      await shot('skills-installed');
      click(textId(tr('hands.skills.view'), true));
      await sleep(500);
      // the declaration is a document a person reads (Markdown, drawn with headings and a list), never JSON
      step('Installed: View the declaration shows the app\'s skills as a readable document, with Copy', !anyText('"app": "notes"') && !anyText('"skills"')
        && hasAny('hands.skills.hide') && !hasAny('hands.skills.view') && !!textId(tr('shell.code.copy'), true));
      sdk.clipboard.set('something else');
      click(textId(tr('shell.code.copy'), true));
      await sleep(350);
      const shownMd = String(sdk.clipboard.get() || '');
      step('Installed: Copy puts that Markdown on the clipboard', shownMd.startsWith(`# ${notes.name}\n`) && shownMd.split('\n').filter((l) => l.startsWith('## ')).length === notes.skills.length
        && shownMd.includes(`**${tr('hands.skills.ways')}:**`) && shownMd.includes(how.replace(/_/g, '\\_')) && !shownMd.includes('{'), shownMd.slice(0, 120));
      await shot('skills-declaration');
      // Export…: into the private home's Downloads, never over a file that is there
      const dl = `${lord.fs.home()}/Downloads`;
      const read = (f) => { try { return lord.fs.read(`${dl}/${f}`, 'text'); } catch (e) { return null; } };
      click(textId(tr('hands.skills.export'), true));
      await sleep(500);
      const one = read('notes.skill.md');
      step('Installed: Export… writes notes.skill.md in Downloads and says where', !!one && one === shownMd && !!textId(tr('logs.exported', { path: '~/Downloads/notes.skill.md' }), true));
      lord.fs.write(`${dl}/notes.skill.md`, 'mine\n');
      click(textId(tr('hands.skills.export'), true));
      await sleep(500);
      step('Installed: a second Export… never replaces the file: notes-2.skill.md', read('notes.skill.md') === 'mine\n' && read('notes-2.skill.md') === shownMd
        && !!textId(tr('logs.exported', { path: '~/Downloads/notes-2.skill.md' }), true));
      click(textId(tr('hands.skills.exportJson'), true));
      await sleep(500);
      let parsed = null; try { parsed = JSON.parse(read('notes.skill.json')); } catch (e) { /* not JSON */ }
      step('Installed: Export JSON writes the machine\'s form, notes.skill.json', !!parsed && parsed.app === 'notes' && parsed.skills.length === notes.skills.length && parsed.skills[0].id === notes.skills[0].id
        && !!textId(tr('logs.exported', { path: '~/Downloads/notes.skill.json' }), true));
      await shot('skills-exported');
      click(textId(tr('hands.skills.hide'), true));
      await sleep(400);
      step('Installed: Hide the declaration', hasAny('hands.skills.view') && !hasAny('hands.skills.hide'));
      for (const full of [false, true]) {
        const text = agentReads(full);
        const secret = [skillName(notes.skills[0]), tr('hands.skills.view'), tr('hands.skills.export'), tr('hands.skills.exportJson'), tr('hands.skills.colHow'), tr('hands.skills.fromLordos'), 'notes.skill.json', 'notes.skill.md'];
        const seen = secret.filter((x) => text.includes(x));
        step(`Installed: an agent${full ? ' at Full control' : ''} reads none of it`, text.includes(tr('settings.section.sound')) && !seen.length, seen.join(' | ') || `${text.length} chars`);
      }
      await go(tr('settings.menu.skillsAvailable'));
      const without = sdk.listApps().filter((a) => a.system && !apps.some((x) => x.id === a.id)).map((a) => sdk.appName(a) || a.name);
      step('Skills → Available: what is to come, and LordOS\'s apps that declare none on purpose, by name, with why', on('available') && has('hands.skills.more') && hasAny('hands.skills.without') && hasAny('hands.skills.withoutWhy') && without.length > 0
        && without.every((nm) => textIds(nm, true).length >= 1) && !hasAny('hands.skills.view') && !hasAny('hands.skills.export') && !anyText(` · ${tr('hands.skills.fromLordos')}`), `${without.length} ${without.filter((nm) => !textIds(nm, true).length).join('|')}`);
      await shot('skills-available');
      await size(1180, 800);
    }

    // ---- 6. Claude Code ----
    await tell({ clients: [claude, other], idle: true });
    await go(tr('hands.settings.agentClaude'));
    step('Claude Code: its level and what the levels mean', on('claude') && has('hands.page.claude') && has('hands.settings.levelsTitle') && has('hands.settings.levelsHint') && has('hands.settings.fullWarn')
      && ['readonly', 'safe', 'approve', 'full'].every((l) => has(`hands.level.${l}`)));
    step('Claude Code: the connection (program, started by, actions)', has('hands.settings.clients') && !!textId(`Claude Code · ${tr('hands.state.granted')}`) && !!textId('/usr/bin/lordos-mcp')
      && [...P.texts.values()].some((s) => s.includes(tr('hands.settings.viaParent', { program: '/usr/bin/claude' })) && s.includes(tr('hands.settings.viaToken')))
      && has('hands.settings.actions', { count: 12 }) && !textId('/usr/local/bin/some-tool'));
    step('Claude Code: the column says connected, and one other program', has('shell.cc.connected') && !has('shell.cc.notConnected') && !!textId(sdk.formatNumber(1, 0)));
    step('Claude Code: Add it to Claude Code, both commands', has('hands.settings.howTitle') && has('hands.settings.how') && !!textId('claude mcp add -s user lordos-mcp -- lordos-mcp') && !!textId('lordos-mcp --headless notes') && has('hands.settings.tokenHint'));
    await shot('claude-code');
    {
      const CMD = 'claude mcp add -s user lordos-mcp -- lordos-mcp';
      const under = (id, top) => { for (let x = id; x; x = P.parent.get(x)) if (x === top) return true; return false; };
      const row = up(textId(CMD), 2);
      const copy = row ? textIds(tr('shell.code.copy')).find((id) => under(id, row)) : null;
      sdk.clipboard.set('something else');
      click(copy);
      await sleep(350);
      step('Claude Code: Copy puts the exact command on the clipboard', String(sdk.clipboard.get() || '') === CMD && textIds(tr('shell.code.copied')).some((id) => under(id, row)));
    }
    P.calls.length = 0;
    await press(tr('hands.level.full'));
    step('Claude Code: Full control waits for the password', has('hands.settings.confirmTitle') && !calls('confirm').length);
    // the draft is one for every page: Alma's switch joins it
    await go(tr('hands.settings.agentAlma'));
    step('Alma: the change made on Claude Code\'s page still waits here', on('alma') && has('hands.settings.confirmTitle'));
    step('Alma: the switch, its level, never above Ask me, the model, Ask Alma to act', has('hands.page.alma') && has('hands.settings.almaUse') && has('hands.settings.almaUseHint') && has('hands.settings.levelsTitle')
      && has('hands.alma.ceiling', { level: tr('hands.level.approve'), max: sdk.formatNumber(12, 0) }) && has('sentinela.settings.model') && !!textId(modelName) && has('writing.settings.openBrain') && has('hands.settings.almaOpen'));
    await press(tr('hands.level.full'));
    await press(tr('contacts.ok'));
    step('Alma: Full control can\'t be chosen; OK asks confirm(on, other, claude full, alma as it was, Alma on)', JSON.stringify(last('confirm')) === '["confirm",true,"approve","full","readonly",true,false,false]', JSON.stringify(last('confirm')));
    await press(tr('hands.level.approve'));
    click(rowEnd(tr('hands.settings.almaUse')));
    await sleep(350);
    await press(tr('contacts.ok'));
    step('Alma: Ask me and the switch off ask confirm(…, alma approve, Alma off)', JSON.stringify(last('confirm')) === '["confirm",true,"approve","full","approve",false,false,false]', JSON.stringify(last('confirm')));
    await press(tr('shell.dialog.cancel'));
    step('Alma: Cancel forgets every change', !has('hands.settings.confirmTitle'));
    await shot('alma');
    await press(tr('hands.settings.almaOpen'), 700);
    step('Alma: Ask Alma to act opens Alma\'s panel', sdk.almaHands ? sdk.almaHands.get().open === true : !!textId(tr('hands.alma.title'), true));
    sdk.closeAlmaPanel();
    await sleep(300);
    await press(tr('writing.settings.openBrain'), 900);
    step('Alma: Open Brain opens the Brain\'s page', has('settings.aiStore.brainNote') && !Object.keys(LABEL).some(on));
    await open('hands/alma');
    step('a link to hands/alma opens Alma\'s page', on('alma'));

    // ---- 7. Other programs ----
    await go(tr('hands.settings.agentOther'));
    step('Other programs: their level, what "other" means, their connection', on('other') && has('hands.page.other') && has('hands.settings.levelsTitle') && has('hands.settings.fullWarn')
      && !!textId(`some-tool · ${tr('hands.state.granted')}`) && !!textId('/usr/local/bin/some-tool') && !textId('/usr/bin/lordos-mcp')
      && [...P.texts.values()].some((s) => s.includes(tr('hands.settings.viaPrompt')) && s.includes(tr('hands.settings.viaParent', { program: '/usr/bin/bash' }))));
    await shot('other-programs');
    P.calls.length = 0;
    await press(tr('hands.level.readonly'));
    await press(tr('contacts.ok'));
    step('Other programs: Read only asks confirm(on, other readonly, …)', JSON.stringify(last('confirm')) === '["confirm",true,"readonly","approve","readonly",true,false,false]', JSON.stringify(last('confirm')));
    await press(tr('shell.dialog.cancel'));

    // ---- 8. no long scroll: each page fits the window (Settings has the list of apps and may scroll a little) ----
    {
      const w = win();
      const hs = {};
      for (const [p, k] of [['claude', 'hands.settings.agentClaude'], ['alma', 'hands.settings.agentAlma'], ['other', 'hands.settings.agentOther'], ['audit', 'hands.settings.auditTitle'], ['settings', 'settings.menu.handsSettings']]) {
        await go(tr(k));
        hs[p] = pageHeight(p);
      }
      const room = w.h - 48 - 40;
      step('the pages are short', ['claude', 'alma', 'other', 'audit'].every((p) => hs[p] > 0 && hs[p] <= room) && hs.settings > 0 && hs.settings <= room * 2, `${JSON.stringify(hs)} room ${room}`);
    }

    // ---- 9. an agent reads none of it, at any level; the rest of Settings it reads ----
    await go(tr('hands.settings.agentClaude'));
    for (const full of [false, true]) {
      const text = agentReads(full);
      const secret = [tr('settings.menu.hands'), tr('settings.menu.skillsInstalled'), tr('settings.menu.handsSettings'), tr('hands.settings.agentAlma'), tr('hands.settings.agentOther'), tr('hands.settings.auditTitle'), tr('hands.settings.levelsTitle'), tr('hands.level.full'), tr('hands.settings.howTitle'), 'lordos-mcp', '/usr/bin/claude', tr('hands.banner.stop'), tr('hands.page.claude')];
      const seen = secret.filter((s) => text.includes(s));
      step(`an agent${full ? ' at Full control' : ''} reads the sidebar and nothing of Hands' pages or column`, text.includes(tr('settings.section.sound')) && !seen.length, seen.join(' | ') || `${text.length} chars`);
    }

    // ---- 10. Stop, paused, Resume ----
    P.calls.length = 0;
    click(textIds(tr('hands.banner.stop'))[0]);
    await sleep(500);
    sdk.handsStatus.set(P.fake);
    await sleep(400);
    step('Claude Code: Stop stops every agent', calls('stop').length === 1 && has('hands.settings.noClients'));
    await close();
    await open('hands', 1800);
    await size(1180, 800);
    {
      const ids = textIds(tr('hands.paused.title')), tg = textId(tr('hands.settings.toggle'));
      const nb = ids.length ? box(ids[0]) : null, tb = tg ? box(tg) : null;
      step('paused: a link to Hands opens General → Settings, the notice first', on('settings') && !!nb && !!tb && nb[1] < tb[1], `${nb ? nb[1] : '-'} ${tb ? tb[1] : '-'}`);
      await shot('paused');
      click(textIds(tr('hands.paused.resume'))[0]);
      await sleep(500);
      sdk.handsStatus.set(P.fake);
      await sleep(400);
      step('paused: Resume asks unhold and serves again', calls('unhold').length === 1 && calls('serve').some((c) => c[1] === true) && !has('hands.paused.title'));
    }

    // ---- 11. a connected agent: the link opens its page (nothing remembered in a new window) ----
    await close();
    await tell({ clients: [claude], hold: false });
    await open('hands', 1800);
    await size(1180, 800);
    step('an agent connected: a link to Hands opens Claude Code', on('claude'));
    await close();
    await tell({ clients: [other] });
    await open('hands', 1800);
    step('only another program connected: its page', on('other'));
    await close();
    await tell({ clients: [] });
    await open('hands', 1800);
    await size(1180, 800);
    step('nobody connected: General → Settings', on('settings'));

    // ---- 12. Esc, and a search that opens the page with the row ----
    key('Escape', 1);
    await sleep(700);
    key('ArrowUp', 103);
    await sleep(200);
    key('Enter', 28);
    await sleep(600);
    step('Esc puts the keyboard back on the menu, on the page\'s row: ↑ and Enter open the one above', on('available'));
    // the field keeps what was typed: its own clear button empties it
    const clearSearch = async () => { click(textIds('✕').find((id) => inSide(box(id)))); await sleep(450); };
    for (const [q, page] of [[tr('hands.settings.auditDays'), 'audit'], [tr('hands.settings.motionTitle'), 'settings'], [tr('hands.settings.howTitle'), 'claude']]) {
      click(textId(tr('settings.section.sound')));
      await sleep(400);
      const field = textId(tr('settings.search'));
      click(field);
      await sleep(250);
      await type(q);
      await sleep(500);
      const found = textIds(tr('settings.section.ai')).some((id) => inSide(box(id))) && !textIds(tr('settings.section.sound')).some((id) => inSide(box(id)));
      key('Enter', 28);
      await sleep(900);
      step(`a search for "${q}" finds AI and opens ${page}`, found && on(page), `found ${found}`);
      await clearSearch();
    }
    {
      click(textId(tr('settings.search')));
      await sleep(250);
      await type(tr('settings.aiStore.alma.tagline'));
      await sleep(500);
      key('Enter', 28);
      await sleep(800);
      step('a search the AI page answers opens the AI page', has('settings.aiStore.alma.title') && !Object.keys(LABEL).some(on));
      await clearSearch();
    }

    // ---- 13. a narrow window: the menu is the section's first page, and "‹" the way back ----
    await open('hands/claude');
    await size(760, 620);
    const backId = () => textIds(rtl ? '›' : '‹').find((id) => box(id)[1] < win().y + 80) || null;
    step('narrow: the page alone, with the way back', on('claude') && !entry(tr('hands.settings.auditTitle')) && !!backId());
    await shot('narrow-page');
    await open('hands/installed');
    step('narrow: Installed is a block per action, no table', hasAny('hands.skills.colHow') && !hasAny('hands.skills.colAction') && !hasAny('hands.skills.colType') && hasAny('hands.skills.view'));
    await shot('narrow-skills-installed');
    click(backId());
    await sleep(600);
    step('narrow: "‹" shows the menu, Hands\' rows last', !backId() && hasAny('settings.menu.hands') && Object.values(LABEL).every((k) => hasAny(k)));
    { const text = agentReads(true); step('narrow: an agent reads AI\'s rows and none of Hands\'', text.includes(tr('settings.aiStore.cap.voice')) && !text.includes(tr('hands.settings.auditTitle')) && !text.includes(tr('settings.menu.skillsInstalled')) && !text.includes(tr('settings.menu.hands')), `${text.length} chars`); }
    // (not Voice's row: in Arabic Sound, in the main column, has the same name)
    { const id = textId(tr('sentinela.name')); for (let i = 0; i < 14; i++) { const b = box(id); ev('wheel', id, b[0] + 5, win().y + 300, -4); await sleep(20); } await sleep(300); }
    await shot('narrow-menu-end');
    click(textId(tr('hands.settings.auditTitle')));
    await sleep(500);
    step('narrow: a row opens its page', on('audit'), JSON.stringify(textIds(tr('hands.settings.auditTitle'), true).map(box)));
    await shot('narrow-row');
    log('done');
  })();
})();
