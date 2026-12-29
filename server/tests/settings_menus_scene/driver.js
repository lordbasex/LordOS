// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_menus_scene (docs/SETTINGS-MENUS.md):
// Settings' menus in the real window. The size it opens at; the main column with its named groups; every row of
// Artificial intelligence and Privacy by a click, in a wide window, at 880 × 600 and in a narrow one (where the menu is
// the first page and "‹" the way back); the links that name a row; the keyboard (one Tab stop, the arrows, Escape), and
// the same keys from an agent; what no agent reaches. On every page no text is squeezed into a column of letters, cut by
// the window's edge or drawn over another. SCENE_SIZE=1400x1000 SCENE_TIMEOUT=560
// SCENE_WAIT=540 (it takes some minutes); run it in ar too, and in the longest languages.
// SCENE_ONLY names the parts to run. Lines "APP-SCENE"; "missing" is a failure.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const tr = (k, v) => sdk.t(k, v), rtl = sdk.direction() === 'rtl';
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  let id = null, n = 0, fails = 0;
  const win = () => sdk.windows.get().find((w) => w.id === id);
  const frame = () => sdk.wm.frame(win());
  const inWin = (b) => { const f = frame(); return !!b && b[0] >= f.x - 1 && b[1] >= f.y - 1 && b[0] < f.x + f.w && b[1] < f.y + f.h; };
  // the Dock and the bar are drawn over a tall window, so the frame alone isn't enough: a node is the window's when it hangs
  // from the node that has the window's own box
  const ofWin = (x) => { const f = frame(); for (let p = x; p; p = P.parent.get(p)) { const b = box(p); if (b && Math.abs(b[0] - f.x) < 2 && Math.abs(b[1] - f.y) < 2 && Math.abs(b[2] - f.w) < 2 && Math.abs(b[3] - f.h) < 2) return true; } return false; };
  const ids = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const x = P.parent.get(raw); if (x && inWin(box(x)) && ofWin(x)) out.push(x); } return out; };
  const step = (what, ok, extra) => { if (!ok) fails++; if (!ok || !/^\./.test(what)) log(`${what.replace(/^\./, '')} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`); };
  const ev = (type, x, a, b, c = 0) => globalThis.__lordEvent(type, x, a, b, c);
  const click = async (x) => { const b = x && box(x); if (!b) return false; const cx = b[0] + b[2] / 2, cy = b[1] + b[3] / 2; ev('move', x, cx, cy); ev('down', x, cx, cy); ev('up', x, cx, cy); await sleep(260); return true; };
  const key = async (name, code) => { globalThis.__lordKey(code, 1, name, '', '', 0); globalThis.__lordKey(code, 0, name, '', '', 0); await sleep(130); };
  const wheel = async (x, by) => { const b = box(x); if (b) for (let i = 0; i < 12; i++) { ev('wheel', x, b[0] + 5, b[1] + 5, by); await sleep(15); } await sleep(250); };
  // the text nodes of the window: [text, box]. In a list that scrolls, what is past its edge is there too: only what is
  // inside the window's frame counts
  // what is typed in a field, or its hint, is cut by the field, not drawn past it
  const drawn = (x) => { const b = box(x); for (let i = 0, p = P.parent.get(x); b && p && i < 3; i++, p = P.parent.get(p)) if (P.fields.has(p)) { const q = box(p), l = Math.max(b[0], q[0]); return [l, b[1], Math.max(1, Math.min(b[0] + b[2], q[0] + q[2]) - l), b[3]]; } return b; };
  const shown = () => { const f = frame(), out = []; for (const [raw, s] of P.texts) { const x = P.parent.get(raw), b = x && drawn(x); if (b && s.trim() && b[0] >= f.x && b[1] >= f.y + 30 && b[0] < f.x + f.w && b[1] < f.y + f.h && ofWin(x)) out.push([s, b, x]); } return out; };
  // no text a few letters wide over many lines, none past the window's trailing edge
  const squeezed = () => shown().filter(([s, b]) => s.length > 5 && b[2] < 60 && b[3] > 44).map(([s, b]) => `${s.slice(0, 24)} ${Math.round(b[2])}x${Math.round(b[3])}`);
  const past = () => { const f = frame(); return shown().filter(([, b]) => b[0] + b[2] > f.x + f.w + 1).map(([s]) => s.slice(0, 30)); };
  const over = () => { const all = shown(), out = []; for (let i = 0; i < all.length; i++) for (let j = i + 1; j < all.length; j++) { const p = all[i][1], q = all[j][1]; if (p[0] < q[0] + q[2] - 2 && q[0] < p[0] + p[2] - 2 && p[1] < q[1] + q[3] - 2 && q[1] < p[1] + p[3] - 2) out.push(`${all[i][0].slice(0, 20)}/${all[j][0].slice(0, 20)}`); } return out; };
  const room = (what) => { const a = squeezed(), b = past(), c = over(); step(`.${what}: every text has its room`, !a.length && !b.length && !c.length, `squeezed: ${a.slice(0, 4).join(' | ')} past the edge: ${b.slice(0, 4).join(' | ')} over: ${c.slice(0, 4).join(' | ')}`); };
  const shot = async (name) => {
    n++;
    ev('move', 0, 2, 2);
    await sleep(900);
    const f = frame(), img = await sdk.media.screenshot('screenshots');
    const r = img ? await sdk.media.saveImage(img, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${Math.round(f.x)} ${Math.round(f.y)} ${Math.round(f.w)} ${Math.round(f.h)} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const hands = { on: true, hold: false, clients: [{ bus: ':1.9', kind: 'claude', name: 'Claude Code', exe: '/usr/bin/lordos-mcp', state: 'granted', token: true, actions: 12, via: '', parent: '' }],
    persist: { stored: true, on: true, lockable: true, nopassword: false, pending: false, levels: { other: 'approve', claude: 'approve', alma: 'approve' }, almaUse: false, android: { claude: false, other: false }, androidApps: [] } };
  const link = async (section, page) => { sdk.wm.open('settings', { args: { section, ...(page ? { page } : {}), nonce: Date.now() + Math.random() } }); await sleep(500); };
  const open = async (section, page, w, h) => {
    if (id && win()) { sdk.wm.close(id, true); await sleep(300); }
    id = sdk.wm.open('settings', { args: { section, ...(page ? { page } : {}), nonce: Date.now() + Math.random() } });
    await sleep(500);
    if (w) { const sw = lord.screen.width, sh = lord.screen.height; sdk.wm.setFrame(id, { x: Math.round((sw - w) / 2), y: Math.max(40, Math.round((sh - h) / 2)), w, h }); }
    await sleep(700);
  };
  // the menu's rows, as apps/settings/menumodel.js names them (settings_menu_test.mjs checks that file; the ids here)
  const AI = [['overview', 'sysinfo.tab.overview'], ['writing', 'writing.name'], ['sentinela', 'sentinela.name'], ['brain', 'settings.aiStore.cap.brain'], ['ear', 'settings.aiStore.cap.ear'], ['voice', 'settings.aiStore.cap.voice'], ['eye', 'settings.aiStore.cap.eye'], ['img', 'settings.aiStore.cap.img']];
  const HANDS = [['hands/claude', 'hands.settings.agentClaude'], ['hands/alma', 'hands.settings.agentAlma'], ['hands/other', 'hands.settings.agentOther'], ['hands/installed', 'settings.menu.skillsInstalled'], ['hands/available', 'settings.menu.skillsAvailable'], ['hands/settings', 'settings.menu.handsSettings'], ['hands/audit', 'hands.settings.auditTitle']];
  const PRIV = [['screen', 'shell.capture.what.screen'], ['camera', 'privacy.perm.camera'], ['microphone', 'privacy.perm.microphone'], ['files', 'settings.menu.files'], ['clipboard', 'privacy.perm.clipboard'], ['remote', 'privacy.perm.remote-input'], ['shortcuts', 'privacy.perm.shortcuts'], ['apps', 'settings.menu.apps'], ['usb', 'sysinfo.section.usb'], ['bluetooth', 'privacy.perm.bluetooth'], ['network', 'privacy.perm.network'], ['rules', 'settings.menu.rules'], ['blocklists', 'firewall.lists.title'], ['activity', 'settings.menu.activity'], ['notifications', 'privacy.perm.notifications'], ['baritem', 'settings.menu.baritem'], ['idle', 'settings.menu.idle'], ['history', 'settings.history.title']];
  // "=…": a name that isn't a text of LordOS (an account, an interface)
  const ACCOUNTS = [['c00000001', '=Personal'], ['c00000002', '=Trabajo'], ['c00000003', '=Fotos'], ['c00000004', '=Servidor de casa']];
  const CLOUD = [['overview', 'sysinfo.tab.overview'], ['computer', 'settings.menu.computer'], ['speed', 'settings.menu.speed'], ['service', 'settings.menu.service']];
  const NET = [['wifi', 'network.type.wifi'], ['vpn', 'passwords.cat.vpn']];
  const LINKS = [['if:enp5s0', '=enp5s0'], ['if:br0', '=br0']];
  const SHARE = [['access', 'settings.menu.access'], ['people', 'settings.sharing.access'], ['connection', 'settings.sharing.video'], ['now', 'settings.sharing.connected'], ['login', 'imager.done.ssh'], ['root', 'settings.users.admin'], ['folders', 'settings.sharing.fs.folders'], ['passwords', 'machines.cfg.sec.secrets']];
  const ALL = [['ai', [...AI, ...HANDS]], ['privacy', PRIV], ['cloud', [...CLOUD.slice(0, 1), ...ACCOUNTS, ...CLOUD.slice(1)]], ['network', [NET[0], ...LINKS, NET[1]]], ['sharing', SHARE]];
  // how a whole section is marked for an agent (sdk/handsdeny.js); Hands' rows in AI are 'never'
  const MARK = { ai: 'open', privacy: 'never', cloud: 'person', network: 'person', sharing: 'never' };
  const each = async (fn) => { for (const [s, list] of ALL) if (!globalThis.SCENE_SECTIONS || globalThis.SCENE_SECTIONS.split(' ').includes(s)) await fn(s, list); };
  // a row of the menu: the 28 px (column) or 40 px (cards) box a label is in, at the menu's width
  const row = (label) => ids(label).map((x) => { let r = x; for (let i = 0; i < 2 && r; i++, r = P.parent.get(r)) { const b = box(r); if (b && (Math.abs(b[3] - 28) < 1 || Math.abs(b[3] - 40) < 1) && b[2] > 180) return r; } return null; }).filter(Boolean)
    .find((r) => { const f = frame(), b = box(r); return rtl ? b[0] + b[2] < f.x + f.w - 218 || f.w < 700 : b[0] > f.x + 218 || f.w < 700; }) || null;
  const sectionName = (s) => tr(`settings.section.${s}`);
  const titled = (s, label) => ids(label ? `${sectionName(s)} · ${label}` : sectionName(s)).some((x) => box(x)[1] < frame().y + 80);
  const denyOf = (x) => { let d = 'open'; for (let p = x; p; p = P.parent.get(p)) { const v = P.deny.get(p); if (v === 'never') return 'never'; if (v) d = 'person'; } return d; };
  const only = (globalThis.SCENE_ONLY || '').split(',').filter(Boolean);
  const part = async (name, fn) => { if (!only.length || only.includes(name)) { try { await fn(); } catch (e) { step(`${name}: ${e && e.stack}`, false); } } };
  // what a row's page is found by, in the menu's own words
  const names = (list) => list.map(([k, l]) => [k, l[0] === '=' ? l.slice(1) : tr(l)]);
  const back = () => ids(rtl ? '›' : '‹').find((x) => { const b = box(x); return b[1] < frame().y + 80; }) || null;

  // every row of a section by a click; narrow: from the menu's cards, and back
  const walk = async (section, list, w, h, narrow) => {
    await open(section, null, w, h);
    const rows = names(list);
    if (narrow) { step(`${section} ${w} × ${h}: the menu is the first page, no way back`, titled(section) && !back()); room(`${section} ${w} the menu`); }
    let done = 0;
    for (const [k, label] of rows) {
      let r = row(label);
      if (!r || box(r)[1] + 28 > frame().y + frame().h) { const any = rows.map(([, l]) => row(l)).find(Boolean); if (any) { await wheel(any, narrow ? -4 : -3); r = row(label); } }
      const ok = await click(r);
      await sleep(250);
      const home = k === 'overview';
      const at = titled(section, home ? null : label);
      if (ok && at) done++;
      step(`.${section} ${w} × ${h}: a click on "${label}" shows it`, ok && at);
      room(`${section}/${k} ${w} × ${h}`);
      if (narrow) { const b = back(); step(`.${section}/${k} ${w}: the way back is ${k.startsWith('hands/') ? 'never' : MARK[section]}`, !!b && denyOf(b) === (k.startsWith('hands/') ? 'never' : MARK[section]), b ? denyOf(b) : 'none'); await click(b); step(`.${section} ${w}: back on the menu`, titled(section) && !back()); }
    }
    log(`${section} ${w} × ${h}: ${done} of ${rows.length} rows by a click`);
  };

  (async () => {
    await sleep(2500);
    globalThis.__sceneHands = hands;
    sdk.handsStatus.set({ ...sdk.handsStatus.get(), ...hands });

    await part('size', async () => {
      id = null; await open('general'); const f = frame();
      step('the window opens at 1000 × 700', Math.round(f.w) === 1000 && Math.round(f.h) === 700, `${Math.round(f.w)} ${Math.round(f.h)}`);
      sdk.wm.resize(id, 930, 640); await sleep(900); await open('general'); const g = frame();
      step('a size the person left is kept', Math.abs(g.w - 930) <= 1 && Math.abs(g.h - 640) <= 1, `${Math.round(g.w)} ${Math.round(g.h)}`);
    });
    await part('column', async () => {
      await open('general', null, 1000, 940);
      const titles = ['look', 'connect', 'input', 'system'].map((k) => tr(`settings.skin.group.${k}`));
      step('the main column: a name over each group', titles.every((x) => ids(x).length));
      room('the main column');
    });
    await part('wide', async () => { await each((s, l) => walk(s, l, 1180, 900)); });
    await part('default', async () => { await each((s, l) => walk(s, l, 1000, 700)); });
    await part('small', async () => { await each((s, l) => walk(s, l, 880, 600)); });
    await part('narrow', async () => { await each((s, l) => walk(s, l, 600, 900, true)); });

    await part('links', async () => {
      await open('general', null, 1000, 700);
      for (const [section, list] of ALL.map(([s, l]) => [s, l.filter(([k]) => k !== 'overview')])) {
        let ok = 0; const want = names(list);
        for (const [k, label] of want) { await link(section, k); if (titled(section, label)) ok++; else step(`.the link ${section} › ${k}`, false); }
        step(`the links to ${section}'s rows, one after another, in a window that is open`, ok === want.length, `${ok} of ${want.length}`);
      }
      await link('network', 'if:wlp3s0'); step('the link to the Wi-Fi card opens Wi-Fi', titled('network', tr('network.type.wifi')));
      await link('cloud', 'c0fffffff'); step('an account that is gone opens Cloud\'s overview', titled('cloud'));
      await link('network', 'if:gone0'); step('an interface that is gone opens the section', shown().some(([s]) => s.startsWith(`${sectionName('network')} · `)));
      sdk.wm.open('settings', { args: { section: 'cloud', page: 'c00000002', sheet: 'encrypt', nonce: Date.now() } }); await sleep(900);
      step('Files\' link for an encrypted folder opens the account and its sheet', titled('cloud', 'Trabajo') && ids(tr('cloud.crypt.nameInFiles')).length > 0);
      await link('general'); await link('cloud', 'c00000002');
      step('… and the sheet doesn\'t come back with a link that has none', titled('cloud', 'Trabajo') && !ids(tr('cloud.crypt.nameInFiles')).length);
      await open('ai', 'hands', 1000, 700); step('the link "hands" opens Claude Code while it is connected', titled('ai', tr('hands.settings.agentClaude')));
      await link('privacy', 'nope'); step('a page that isn\'t a row opens the section', sectionName('privacy') && shown().some(([s]) => s.startsWith(`${sectionName('privacy')} · `)));
      await link('ai', 'hands/alma'); await link('ai', 'voice'); await link('ai', 'hands'); step('… and later, the page of Hands used last', titled('ai', tr('hands.settings.agentAlma')));
      await link('ai'); step('a link to the section alone opens the overview', titled('ai'));
    });

    await part('keys', async () => {
      for (const agent of [false, true]) {
        await open('ai', 'eye', 1000, 700);
        globalThis.__sceneAgent = false;
        const label = (k) => tr([...AI, ...HANDS].find((r) => r[0] === k)[1]);
        const area = () => names([...AI, ...HANDS]).find(([k, l]) => titled('ai', k === 'overview' ? null : l))?.[0];
        await click(row(label('eye')));                       // the person's click: the row has the keyboard
        globalThis.__sceneAgent = agent;
        const who = agent ? 'an agent' : 'the person';
        await key('ArrowDown', 108); await key('Enter', 28); step(`${who}: ↓ and Enter open the next row`, area() === 'img', area());
        await key('ArrowDown', 108); await key('Enter', 28); step(`${who}: ↓ and Enter from the last ordinary row ${agent ? 'stay on it' : 'open Hands\' first'}`, area() === (agent ? 'img' : 'hands/claude'), area());
        await key('End', 107); await key('Enter', 28); step(`${who}: End ${agent ? 'goes nowhere' : 'goes to the last row'}`, area() === (agent ? 'img' : 'hands/audit'), area());
        await key('Home', 102); await key('Enter', 28); step(`${who}: Home goes to the first row`, area() === 'overview', area());
        globalThis.__sceneAgent = false;
      }
      // the focus put on a Hands row by the person, then an agent's Enter and Space
      await open('ai', null, 1000, 700);
      await click(row(tr('hands.settings.agentOther'))); await key('ArrowDown', 108);
      globalThis.__sceneAgent = true; await key('Enter', 28); await key(' ', 57);
      step('an agent\'s Enter on a Hands row where the person left the keyboard opens nothing', titled('ai', tr('hands.settings.agentOther')));
      globalThis.__sceneAgent = false; await key('Enter', 28);
      step('… and the person\'s does', titled('ai', tr('settings.menu.skillsInstalled')));
      // a narrow window: the same rows as cards, and Escape goes back to them
      await open('ai', null, 600, 900);
      await click(row(tr('settings.aiStore.cap.voice'))); step('narrow: a card opens its page', titled('ai', tr('settings.aiStore.cap.voice')));
      await key('Escape', 1); step('narrow: Escape goes back to the menu', titled('ai') && !back());
      globalThis.__sceneAgent = true;
      await key('Tab', 15); for (let i = 0; i < 20; i++) await key('ArrowDown', 108); await key('Enter', 28);
      step('narrow: an agent\'s keys open no page of Hands', !names(HANDS).some(([, l]) => titled('ai', l)));
      globalThis.__sceneAgent = false;
    });

    // what may an agent touch: the strongest mark over each row, in both widths; and what it reads of the window
    await part('deny', async () => {
      const read = (full) => { try { return String(JSON.parse(globalThis.__lordHands('read', JSON.stringify({ window: id, open: !!full }))).text || ''); } catch (e) { return `failed: ${e.message}`; } };
      for (const [w, h] of [[1000, 940], [600, 940]]) {
        await open('ai', null, w, h);
        const seen = (list) => names(list).map(([k, l]) => [k, row(l)]).filter(([, r]) => r);
        step(`${w} px: AI's own rows are open to an agent, Hands' are never`, seen(AI).length === AI.length && seen(AI).every(([, r]) => denyOf(r) === 'open') && seen(HANDS).length > 3 && seen(HANDS).every(([, r]) => denyOf(r) === 'never'), `${seen(AI).length} ${seen(HANDS).length}`);
        for (const full of [false, true]) { const text = read(full); step(`${w} px: an agent reads AI's rows and none of Hands'${full ? ', at full control' : ''}`, text.includes(tr('settings.aiStore.cap.voice')) && !text.includes(tr('settings.menu.handsSettings')) && !text.includes(tr('hands.settings.auditTitle')), text.slice(0, 60)); }
        await open('privacy', null, w, h);
        step(`${w} px: every row of Privacy is never`, seen(PRIV).length > 5 && seen(PRIV).every(([, r]) => denyOf(r) === 'never'));
        await open('sharing', null, w, h);
        step(`${w} px: every row of Sharing is never`, seen(SHARE).length > 5 && seen(SHARE).every(([, r]) => denyOf(r) === 'never'));
        for (const full of [false, true]) step(`${w} px: an agent reads nothing of Sharing's menu${full ? ', at full control' : ''}`, !read(full).includes(tr('settings.sharing.fs.folders')));
        for (const [s, list, word] of [['network', NET, 'enp5s0'], ['cloud', CLOUD, tr('settings.menu.computer')]]) {
          await open(s, null, w, h);
          step(`${w} px: every row of ${s} is the person's`, seen(list).length === list.length && seen(list).every(([, r]) => denyOf(r) === 'person'), String(seen(list).length));
          step(`${w} px: an agent reads the menu of ${s} only at full control`, !read(false).includes(word) && read(true).includes(word));
        }
        await open('privacy', null, w, h);
        for (const full of [false, true]) step(`${w} px: an agent reads nothing of Privacy's menu${full ? ', at full control' : ''}`, !read(full).includes(tr('settings.menu.baritem')) && !read(full).includes(tr('settings.menu.files')));
      }
    });

    // last of the checks: it doesn't come back from it
    await part('empty', async () => {
      P.bare();
      for (const [w, h] of [[1000, 700], [600, 900]]) {
        const bare = [['cloud', CLOUD], ['network', [['if:enp5s0', '=enp5s0'], ...NET]], ['sharing', SHARE.filter(([k]) => k !== 'root' && k !== 'passwords')]];
        for (const [s, list] of bare) await walk(s, list, w, h, w < 700);
        step(`${w} px: the administrator's sign-in and the sharing passwords have no row`, !row(tr('settings.users.admin')) && !row(tr('machines.cfg.sec.secrets')));
      }
      await open('network', null, 1000, 700); { const a = row('enp5s0'), b = row(tr('network.type.wifi')); step('with no Wi-Fi card the cable is first', !!a && !!b && box(a)[1] < box(b)[1]); }
    });

    await part('pictures', async () => {
      await open('ai', null, 1000, 700); await shot('ai-overview');
      await open('ai', 'brain', 1180, 860); await shot('ai-brain');
      await open('ai', 'hands/claude', 1180, 860); await shot('ai-hands-claude');
      await open('ai', 'hands/settings', 1000, 700); await shot('ai-hands-settings');
      sdk.markDeviceUse?.('camera', 'camera', true);
      await open('privacy', 'camera', 1000, 700); await shot('privacy-camera');
      await link('privacy', 'screen'); await shot('privacy-screen');
      await link('privacy', 'network'); await shot('privacy-network');
      await link('privacy', 'files'); await shot('privacy-files');
      await open('privacy', 'network', 880, 600); await shot('privacy-880');
      await open('privacy', null, 600, 860); await shot('narrow-menu');
      await click(row(tr('privacy.perm.camera'))); await sleep(300); await shot('narrow-page');
      await open('keyboard', null, 1000, 940); await shot('main-column');
    });
    await part('pictures2', async () => {
      await open('cloud', null, 1000, 700); await shot('cloud-overview');
      await open('cloud', 'c00000002', 1180, 860); await shot('cloud-account');
      await open('cloud', 'computer', 1000, 700); await shot('cloud-computer');
      await link('cloud', 'service'); await shot('cloud-service');
      await open('network', null, 1000, 700); await shot('network-wifi');
      await link('network', 'if:enp5s0'); await shot('network-cable');
      await link('network', 'vpn'); await shot('network-vpn');
      await open('sharing', 'access', 1000, 700); await shot('sharing-access');
      await open('sharing', 'people', 1000, 860); await shot('sharing-people');
      await link('sharing', 'root'); await shot('sharing-root');
      await link('sharing', 'login'); await shot('sharing-login');
      await link('sharing', 'folders'); await shot('sharing-folders');
      await open('network', null, 600, 860); await shot('narrow-network');
      await open('cloud', 'c00000002', 600, 860); await shot('narrow-account');
      await open('sharing', 'folders', 880, 600); await shot('sharing-880');
    });
    log(`${fails} failures`);
    log('done');
  })().catch((e) => { log(`stopped missing ${e && e.stack}`); log('done'); });
})();
