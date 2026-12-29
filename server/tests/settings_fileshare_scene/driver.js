// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_fileshare_scene (GitHub #528): Settings →
// Sharing → Folder sharing over a made-up root side: turning it on asks for what is missing in order (Samba, the folder,
// the password), then the page with it on, a folder changed, and removing it. SCENE_SIZE=1440x2400; run it in es, ar and
// de too. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const shown = (label) => textIds(label).length > 0;
  const has = (part) => { for (const [raw, s] of P.texts) if (s.includes(part)) { const id = P.parent.get(raw); if (id && box(id)) return true; } return false; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const press = (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  const click = (label, i = 0) => { const l = textIds(label); if (!l.length) return false; press(l[i < 0 ? l.length + i : i]); return true; };
  const T = (k, v) => sdk.t(`settings.sharing.fs.${k}`, v);
  let n = 0;
  // down to the end of the page, where the section is
  const down = async () => { const id = textIds(T('title'))[0]; const b = id && box(id); for (let i = 0; b && i < 40; i++) { ev('wheel', id, b[0] + 5, b[1] + 5, -3); await sleep(16); } await sleep(300); };
  const shot = async (name) => {
    n++;
    await down();
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const rtl = typeof sdk.direction === 'function' && sdk.direction() === 'rtl';
  // the control at the end of the row that has this label (the start of it in Arabic)
  const rowEnd = (label) => {
    let row = textIds(label)[0];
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
  const toggle = async (label) => { const id = rowEnd(label); if (id) press(id); return !!id; };
  (async () => {
    await sleep(2500);
    const home = lord.fs.home();
    try { lord.fs.mkdir(`${home}/Photos`); } catch (e) { /* there */ }
    sdk.wm.open('settings', { args: { section: 'sharing', page: 'folders' } });
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'settings');
    if (w) { sdk.wm.resize(w.id, 1000, 3200); sdk.wm.center(w.id); }
    await sleep(1500);
    step('the section, off', shown(T('title')) && shown(T('toggle')));
    step('says that Samba is installed the first time', shown(T('hintInstall')));
    step('nothing else while it is off (its name is the menu\'s row)', textIds(T('folders')).length === 1 && !shown(T('passwords')));
    await shot('off');
    const t = await toggle(T('toggle'));
    await sleep(2500);
    step('turning it on prepares, installs and asks for a folder', t && P.asked.some((a) => a === 'fileshare-prepare') && P.asked.some((a) => a === 'pkg-install samba') && has(T('pick')), P.asked.join(' ; '));
    await shot('folder');
    // the picker's own work is tested elsewhere: what it gives is given here through root's side
    P.root.shares = [{ name: 'Photos', owner: 'demo', mine: true, access: 'rw', guests: false, state: 'ok', path: `${home}/Photos`, people: { bob: 'ro' } }];
    sdk.wm.close(w.id);
    await sleep(700);
    sdk.wm.open('settings', { args: { section: 'sharing', page: 'folders' } });
    await sleep(2000);
    const w2 = (sdk.windows.get() || []).filter((x) => x.app === 'settings').pop();
    if (w2) { sdk.wm.resize(w2.id, 1000, 3200); sdk.wm.center(w2.id); }
    await sleep(1200);
    await toggle(T('toggle'));
    await sleep(1800);
    step('then for the password', shown(T('passwordFor', { name: 'demo' })) && shown(T('passwordHint', { count: 10 })));
    step('and is not on yet', !P.asked.includes('fileshare-set on'));
    await shot('password');
    click(sdk.t('settings.sharing.root.cancel'));
    await sleep(500);
    P.root.passwords = ['demo'];
    P.clients = ['192.168.1.34'];
    await toggle(T('toggle'));
    await sleep(3200);
    step('with everything there it goes on', P.asked.includes('fileshare-set on') && P.root.on);
    step('the folder and who may do what', has('~/Photos') && has(T('readWrite')));
    step('who is connected', shown('192.168.1.34'));
    // the passwords are another row of the menu
    click(sdk.t('machines.cfg.sec.secrets'));
    await sleep(700);
    step('who has a password and who has not', shown(T('passwordSet')) && shown(T('passwordUnset')) && !has('~/Photos'));
    await shot('passwords');
    click(T('folders'), 0);
    await sleep(700);
    step('and back: the folder', has('~/Photos'));
    await shot('on');
    step('Change opens the folder\'s form', click(T('change')));
    await sleep(700);
    step('with everybody in it', shown(T('you')) && shown(T('everything')));
    await shot('change');
    click(sdk.t('settings.sharing.save'), -1);
    await sleep(1200);
    step('it is saved as it was', P.asked.some((a) => a === `fileshare-folder set|Photos|${home}/Photos|rw|bob:ro|0`), P.asked.slice(-3).join(' ; '));
    P.net = { here: false, networks: [{ wifi: true, name: 'Café del puerto', state: 'new', id: 'c'.repeat(32) }] };
    await sleep(2600);
    step('paused says where and offers to share there', has(T('pausedOn', { name: 'Café del puerto' })) && shown(T('shareHere')));
    await shot('paused');
    const asked = P.asked.length;
    click(T('shareHere'));
    await sleep(900);
    step('Share here too asks for it', P.asked.slice(asked).includes(`fileshare-set on|${'c'.repeat(32)}`));
    P.net = { here: true, networks: [{ wifi: true, name: 'Café del puerto', state: 'known', id: 'c'.repeat(32) }] };
    await sleep(2600);
    step('and then it is not paused', !has(T('pausedOn', { name: 'Café del puerto' })));
    click(T('removeAll'));
    await sleep(600);
    step('removing asks first', shown(T('removeConfirm')) && !P.asked.includes('fileshare-remove'));
    await shot('remove');
    log('done');
  })();
})();
