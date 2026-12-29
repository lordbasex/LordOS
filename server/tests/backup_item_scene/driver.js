// driver.js — goes after the theme bundle in tests/app_scene_headless.sh backup_item_scene (0.8.10): Backups' item by
// the clock, like Time Machine's, in any official theme (run it with default, classic, workspaces and luna, dark and
// light). The backup status is pushed here by hand (__lordBackup, as lord-server pushes it), so nothing is copied.
// Checks: off by default; on from the setting; idle is still (no timer); its menu (Last backup, Next, Back Up Now, Open
// Backups) with Back Up Now final for Hands; running turns only the arrow's node and the menu says the percentage and
// Stop Backing Up (final); back to idle the timer stops; an error shows the badge; Reduce motion breathes instead of
// turning. Then several jobs and destinations (docs/BACKUP-JOBS.md 7.3): the jobs of the approved screens and the statuses of
// tests/fixtures/backup-status-jobs.json (setup.sh puts it in the scene's home), what each row says, Pause, Stop and Copy
// Everything Now with what they ask for, the keyboard, a notice, once, and Backups turned off and on. Screenshots: idle, its menu, mid-spin, the running menu, the error badge, the pulse, and the menus of several jobs.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const shownText = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const up = (id, k) => { let x = id; for (let i = 0; i < k && x; i++) x = P.parent.get(x); return x; };
  const arcs = () => [...P.styles].filter(([id, s]) => s.width === 16 && s.height === 16 && s.borderRadius === 8 && (s.borderLeftColor === 'transparent' || s.borderLeftColor === 0) && box(id)).map(([id]) => id);
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const press = async (id, b = 0) => { const r = box(id); const [x, y] = [r[0] + r[2] / 2, r[1] + r[3] / 2]; ev('move', id, x, y); ev('down', id, x, y, b); ev('up', id, x, y, b); await sleep(500); };
  const esc = async () => { globalThis.__lordKey(1, 1, 'Escape', '', 'escape', 0); globalThis.__lordKey(1, 0, 'Escape', '', '', 0); await sleep(400); };
  let n = 0;
  const shot = async (name, wait = 600) => {
    n++;
    await sleep(wait);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const now = Math.floor(Date.now() / 1000);
  const today = new Date(); today.setHours(5, 45, 0, 0);
  const base = {
    state: 'idle', battery: false, userPause: false, dest: '/media/scene/Backup Disk', destAvailable: true, destFree: 4e11, destTotal: 1e12,
    next: now + 2400, lastOk: Math.floor(today.getTime() / 1000),
    progress: { files: 0, totalFiles: 0, bytes: 0, totalBytes: 0, copied: 0, linked: 0, file: '' },
    last: { when: Math.floor(today.getTime() / 1000), ok: 1, id: 'x', files: 1200, copied: 10, linked: 1190, bytes: 5e8, errors: 0, secs: 12, error: null, machinesBusy: 0, machinesBusyNames: [], machinesLeftOut: 0 },
    restore: { done: false, ok: false, id: '', files: 0, keptBoth: 0, replaced: 0, skipped: 0, errors: 0, error: null, count: 0, index: 0, current: null, failedCount: 0, failed: [] },
    encryption: true, destEncrypted: false, encrypted: false, locked: false, unlock: { done: false, ok: false, error: '' },
  };
  const push = (st) => globalThis.__lordBackup(st);
  const running = (pct) => ({ ...base, state: 'running', progress: { files: 420, totalFiles: 1000, bytes: pct * 1e6, totalBytes: 100e6, copied: 40, linked: 380, file: 'Documents/report.odt' } });
  // ---- several jobs ----
  const FIXTURE_NOW = 1798496460;
  const json = (x) => JSON.parse(JSON.stringify(x));
  const cases = JSON.parse(lord.fs.read(`${lord.fs.home()}/backup-status-jobs.json`));
  const TIMES = ['next', 'lastOk', 'seen', 'oldest', 'when', 'copied'];
  const shift = (x, by) => { for (const k of Object.keys(x)) if (x[k] && typeof x[k] === 'object') shift(x[k], by); else if (TIMES.includes(k) && x[k] > 1e9) x[k] += by; return x; };
  const es = sdk.locale.get().lang.startsWith('es');
  // the jobs of the approved screens: Personal copying to a second disk, Work with a disk away for 9 days, Photos up to date
  const story = (over = {}) => {
    const model = cases.one.status.jobs[0].dests[0];
    const clock = (day, hh, mm) => { const d = new Date(); d.setDate(d.getDate() + day); d.setHours(hh, mm, 0, 0); return Math.floor(d.getTime() / 1000); };
    const dest = (id, o) => ({ ...json(model), ...o, id, seen: o.seen || now, last: { ...json(model.last), when: o.lastOk || 0, ok: o.lastOk ? 1 : 0, ...o.last } });
    const D = {
      a: { lastOk: clock(0, 0, 1), next: now + 2400 }, b: { lastOk: clock(-1, 3, 0), next: 0, state: 'running', progress: { files: 4000, totalFiles: 12000, bytes: 7.6e9, totalBytes: 20e9, copied: 10, linked: 0, file: '' } },
      c: { lastOk: now - 9 * 86400, seen: now - 9 * 86400 - 60, state: 'nodest', available: false, late: true, next: 0 }, d: { lastOk: clock(0, 0, 1), next: clock(1, 3, 0) },
      e: { lastOk: clock(-1, 22, 0), next: clock(1, 22, 0) }, ...over,
    };
    const disk = es ? { a: 'Respaldo', b: 'Disco Viaje', c: 'Disco Oficina' } : { a: 'Backup', b: 'Travel', c: 'Office' };
    const place = (id, k, interval) => ({ id, path: `/media/scene/${disk[k]}`, include: null, interval, at: null, encrypt: false });
    const config = { version: 1, rev: 5, pauseOnBattery: true, off: false, jobs: [
      { id: '00000000', name: '', icon: 'home', sources: [''], exclude: [], dests: [place('000000aa', 'a', 'hourly'), place('000000bb', 'b', 'daily')] },
      { id: '11111111', name: es ? 'Trabajo' : 'Work', icon: 'code', sources: ['Projects'], exclude: [], dests: [place('000000cc', 'c', 'daily'), place('000000dd', 'a', 'weekly')] },
      { id: '22222222', name: es ? 'Fotos y videos' : 'Photos and videos', icon: 'pictures', sources: ['Pictures'], exclude: [], dests: [place('000000ee', 'a', 'daily')] }] };
    const jobs = [{ id: '00000000', dests: [dest('000000aa', D.a), dest('000000bb', D.b)] }, { id: '11111111', dests: [dest('000000cc', D.c), dest('000000dd', D.d)] }, { id: '22222222', dests: [dest('000000ee', D.e)] }];
    const at = jobs.flatMap((j) => j.dests.filter((d) => d.state === 'running').map((d) => ({ kind: 'backup', job: j.id, dest: d.id, silent: false })));
    return { config, status: { ...json(base), rev: 5, off: false, settings: 'ok', now: at, choices: [], jobs } };
  };
  const give = (c) => { P.fake.config = c.config; P.fake.status = c.status; push(c.status); };
  const quiet = async () => { for (const n of sdk.notifyHistory.get()) sdk.dismissNotification(n.id); await sleep(500); };     // no banner over the menus
  const says = (s) => [...P.texts].some(([raw, x]) => x === s && P.parent.get(raw) && box(P.parent.get(raw)));
  const hasText = (s) => [...P.texts].some(([raw, x]) => x.includes(s) && P.parent.get(raw) && box(P.parent.get(raw)));
  async function severalJobs(btn, badges, fin) {
    const { t } = sdk;
    const what = (disk, key, vars) => t('backupbar.line', { disk, what: t(`backupbar.${key}`, vars) });
    const S = story(), name = (k) => S.config.jobs[k].name || t('backupbar.personal'), disk = (j, d) => S.config.jobs[j].dests[d].path.split('/').pop();
    give(S);
    await sleep(500);
    step('jobs: the badge stays while another one copies', badges() === 1);
    await quiet();
    await press(btn);
    step('jobs: Work: the disk is away for 9 days, and nothing else', says(name(1)) && says(what(disk(1, 0), 'awayDays', { count: 9 })));
    step('jobs: Personal: up to date, and copying', hasText(what(disk(0, 1), 'copyingPct', { pct: sdk.formatNumber(38, 0) })) && hasText(`${disk(0, 0)}: `));
    step('jobs: Photos', says(name(2)));
    const pause = shownText(t('backupbar.pauseAll')), stop = shownText(t('backupbar.stop'));
    step('jobs: Pause All and Stop, final for Hands', !!pause && !!stop && fin(pause) && fin(stop));
    const tops = [name(1), name(0), name(2)].map((s) => box(shownText(s))[1]);
    step('jobs: the worst first', tops[0] < tops[1] && tops[1] < tops[2], tops.join(','));
    await shot('jobs-menu', 200);
    P.asked.length = 0;
    await press(stop);
    step('jobs: Stop stops everything', JSON.stringify(P.asked) === '[["cancel",null]]' || JSON.stringify(P.asked) === '[["cancel"]]', JSON.stringify(P.asked));
    // all well, then Copy Everything Now with the keyboard
    const okD = { lastOk: S.status.jobs[1].dests[1].lastOk, next: now + 90000 };
    const well = story({ b: okD, c: okD });
    give(well);
    await sleep(500);
    step('jobs: all well, no badge', badges() === 0);
    await press(btn);
    const all = shownText(t('backupbar.copyAll'));
    step('jobs: Copy Everything Now, final for Hands', !!all && fin(all));
    await shot('jobs-well', 200);
    P.asked.length = 0;
    const key = async (k) => { globalThis.__lordKey(1, 1, k, '', k.toLowerCase(), 0); globalThis.__lordKey(1, 0, k, '', '', 0); await sleep(150); };
    await key('End'); await key('ArrowUp'); await key('Return');
    if (!P.asked.length) await key('Enter');
    step('jobs: by the keyboard, everything is asked for', JSON.stringify(P.asked) === '[["runNow",{"all":true}]]', JSON.stringify(P.asked));
    // … which ends in one notice
    const end = json(well.status), t1 = Math.floor(Date.now() / 1000) + 1;
    for (const j of end.jobs) for (const d of j.dests) { d.last.when = t1; d.lastOk = t1; }
    push(end);
    await sleep(700);
    step('jobs: one notice at the end', says(t('backupbar.notice.done', { count: 5 })), String(sdk.notifyHistory.get().length));
    // a failure: told once, not at each try
    const n0 = sdk.notifyHistory.get().length;
    for (let i = 2; i < 5; i++) {
      const bad = json(end), d = bad.jobs[1].dests[1];
      Object.assign(d, { state: 'failed' }); Object.assign(d.last, { when: t1 + i, ok: 0, error: 'backup.noSpace' });
      push(bad);
      await sleep(250);
    }
    step('jobs: a failure is told once', sdk.notifyHistory.get().length === n0 + 1, String(sdk.notifyHistory.get().length - n0));
    step('jobs: … which one and where', says(t('backupbar.notice.failed', { job: name(1), disk: disk(1, 1) })));
    await shot('jobs-notice', 300);
    await quiet();
    // every state
    for (const c of ['busy', 'silent', 'off', 'damaged']) {
      give(shift(json(cases[c]), now - FIXTURE_NOW));
      await sleep(400);
      await quiet();
      await press(btn);
      await shot(`jobs-${c}`, 300);
      await esc();
    }
    // Backups turned off and on in Settings → Apps
    give(well);
    P.asked.length = 0;
    const r = sdk.deactivateApp('backup');
    await sleep(300);
    const sent = P.asked.filter((a) => a[0] === 'configure').map((a) => a[1]);
    step('off: only `off` changes', r.ok && sent.length === 1 && sent[0].off === true && JSON.stringify(sent[0].jobs) === JSON.stringify(well.config.jobs), `${JSON.stringify(r)} ${sent.length}`);
    // on again, while the settings can't be saved at first (somebody else changed them)
    P.fake.refuse = 'backup.changedMeanwhile';
    P.asked.length = 0;
    sdk.activateApp('backup');
    P.fake.refuse = null;
    push({ ...well.status, rev: 6, off: true });
    push({ ...well.status, rev: 7, off: true });
    await sleep(300);
    const back = P.asked.filter((a) => a[0] === 'configure').map((a) => a[1]);
    step('on again: tried until it is saved, each schedule as it was', back.length === 2 && P.fake.config.off === false && JSON.stringify(P.fake.config.jobs) === JSON.stringify(well.config.jobs), String(back.length));
    P.fake.config = null; P.fake.status = null;
  }

  (async () => {
    await sleep(3000);
    push(base);
    await sleep(300);
    step('off by default: no icon', arcs().length === 0);
    sdk.settings.set(sdk.menuBarPatch(sdk.settings.get(), 'backup', true));
    await sleep(800);
    const arc = arcs()[0];
    step('turned on: the icon shows', !!arc);
    if (!arc) { log('done'); return; }
    const rotor = up(arc, 1), btn = up(arc, 3), ib = box(btn);
    log(`icon at ${ib.map(Math.round).join(',')}`);
    const moves = (since) => P.anim.filter((a) => a.at >= since);
    let t0 = Date.now();
    await sleep(1200);
    step('idle: still (no timer)', moves(t0).length === 0, String(moves(t0).length));
    await shot('idle');
    // the menu
    await press(btn);
    const last = shownText(sdk.t('backup.lastOk', { when: sdk.t('backup.todayAt', { time: sdk.formatTime(today) }) }));
    const nowRow = shownText(sdk.t('backup.now')), open = shownText(sdk.t('backup.item.open'));
    step('menu: Last backup today at 05:45', !!last);
    step('menu: Next', [...P.texts.values()].some((s) => s.startsWith(sdk.t('backup.next', { when: '' }).trim())));
    step('menu: Back Up Now and Open Backups', !!nowRow && !!open);
    const fin = (id) => { for (let x = id, i = 0; x && i < 3; x = P.parent.get(x), i++) if ((P.props.get(x) || {}).handsFinal === true) return true; return false; };
    step('Back Up Now is final for Hands', !!nowRow && fin(nowRow));
    step('Open Backups is not final', !!open && !fin(open));
    await shot('idle-menu');
    await esc();
    // running: only the arrow turns
    push(running(42));
    await sleep(300);
    t0 = Date.now();
    await sleep(1500);
    const m = moves(t0);
    step('running: the arrow turns', m.filter((a) => a.k === 'rotate').length >= 15, String(m.length));
    step('running: only the arrow node is set', m.length > 0 && m.every((a) => a.id === rotor), [...new Set(m.map((a) => a.id))].join(','));
    await shot('spin', 100);
    await press(btn);
    step('menu: Backing Up… 42 %', !!shownText(sdk.t('backup.item.backingUpPct', { pct: sdk.formatNumber(42, 0) })));
    const stop = shownText(sdk.t('backup.item.stop'));
    step('menu: Stop Backing Up, final for Hands', !!stop && fin(stop));
    await shot('spin-menu', 200);
    await esc();
    // back to idle: the timer stops
    push(base);
    await sleep(400);
    t0 = Date.now();
    await sleep(1200);
    step('idle again: the timer stopped', moves(t0).length === 0, String(moves(t0).length));
    // error: the badge (the disk not connected)
    const badges = () => [...P.styles].filter(([id, s]) => s.width === 10 && s.height === 10 && s.borderRadius === 5 && box(id) && P.parent.get(id) === btn).length;
    step('idle: no badge', badges() === 0);
    push({ ...base, destAvailable: false });
    await sleep(600);
    step('error: the badge', badges() === 1);
    await shot('error');
    await press(btn);
    step('menu: the disk is not connected', !!shownText(sdk.t('backup.destMissing')));
    await shot('error-menu', 200);
    await esc();
    // Reduce motion: a slow breath, no turning
    sdk.settings.set({ reduceMotion: true });
    push(running(64));
    await sleep(300);
    t0 = Date.now();
    await sleep(1500);
    const r = moves(t0);
    step('Reduce motion: no turning, a pulse', r.length > 0 && r.every((a) => a.k === 'opacity' && a.id === rotor), `${r.length} ${[...new Set(r.map((a) => a.k))].join(',')}`);
    await shot('pulse', 100);
    sdk.settings.set({ reduceMotion: false });
    push(base);
    try { await severalJobs(btn, badges, fin); } catch (e) { step(`several jobs: ${e && e.message} ${e && e.stack}`, false); }
    push(base);
    sdk.settings.set(sdk.menuBarPatch(sdk.settings.get(), 'backup', false));
    await sleep(800);
    step('turned off: the icon goes', arcs().length === 0);
    log('done');
  })();
})();
