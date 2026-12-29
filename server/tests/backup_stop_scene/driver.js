// driver.js — goes after the theme bundle (tests/backup_stop_scene.sh): Backups' window over the real backup thread and a disk that takes its time for some
// calls (slowcalls_preload.c). In each phase of a backup, Stop from the window, from the menu bar item and with the command: it ends in about a second, it
// doesn't begin again, and "Copy everything now" works after it; Pause, and going on. Where the kernel can't be cut (the disk saves), it says so.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene, t = sdk.t;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const all = (label) => [...P.texts].filter(([raw, s]) => s === label && box(P.parent.get(raw))).map(([raw]) => P.parent.get(raw));
  const has = (part) => [...P.texts].some(([raw, s]) => s.includes(part) && box(P.parent.get(raw)));
  const press = (id) => { const r = id && box(id); if (!r) { log('something to press missing'); return; } const p = [r[0] + r[2] / 2, r[1] + r[3] / 2]; ev('move', id, ...p); ev('down', id, ...p); ev('up', id, ...p); };
  const status = () => lord.backup.status();
  const dest = () => status().jobs[0].dests[0];
  const H = lord.fs.home();
  const put = (name, text) => lord.fs.write(`${H}/${name}`, text);
  const slow = (line) => put('slow.txt', line ? `${line}\n` : '');
  const until = async (fn, ms = 20000) => { const t0 = Date.now(); while (Date.now() - t0 < ms) { if (fn()) return Date.now() - t0; await sleep(15); } return -1; };
  let n = 0;
  const shot = async (what) => {
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${H}/shot-${++n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${what} ${r && r.ok !== false ? 'saved' : 'missing'}`);
  };
  const icon = () => { const a = [...P.styles].find(([id, s]) => s.width === 16 && s.height === 16 && s.borderRadius === 8 && (s.borderLeftColor === 'transparent' || s.borderLeftColor === 0) && box(id)); let x = a && a[0]; for (let i = 0; i < 3 && x; i++) x = P.parent.get(x); return x; };
  const esc = async () => { globalThis.__lordKey(1, 1, 'Escape', '', 'escape', 0); globalThis.__lordKey(1, 0, 'Escape', '', '', 0); await sleep(350); };
  const command = async (line) => {
    if (lord.fs.exists?.(`${H}/answer`)) lord.fs.remove?.(`${H}/answer`);
    put('answer', ''); put('ask', line);
    let a = '';
    await until(() => { try { a = String(lord.fs.read(`${H}/answer`, 'text')).trim(); } catch (e) { a = ''; } return !!a; }, 15000);
    return a;
  };
  const M = '/media/scene/Respaldo/LordOS-Backups';
  const HOME = '/home/', DISK = '/Respaldo/';
  // the phase, what is slow in it, and when it is in the middle
  const PHASES = [
    ['count', `6 ${HOME} lstat open`, (p) => p.phase === 'count' && p.totalFiles > 60, 'counting'],
    ['copy', `12 ${DISK} link`, (p) => p.phase === 'copy' && p.files > 60, null],
    ['large', `400 ${DISK} write`, (p) => p.phase === 'copy' && p.file.includes('video.mov') && p.bytes > 12e6, null],
    ['clean', `12 ${DISK} unlink`, (p) => p.phase === 'clean', 'cleaning'],
    ['save', `6000 ${DISK} syncfs`, (p) => p.phase === 'save', 'saving'],
  ];
  let runs = 0;

  const begin = async (phase, line, there) => {
    if (phase === 'large') { put('Fotos/video.mov', 'x'.repeat(8e6 + ++runs).repeat(4)); await sleep(1200); }
    if (phase === 'clean') await command('plant');          // what another run left
    slow(line);
    await sleep(120);
    if (dest().state !== 'running') press(all(t('backup.nowAll'))[0]);
    const ok = await until(() => { const d = dest(); return d.state === 'running' && there(d.progress); }, 25000);
    step(`${phase}: in the middle of it`, ok >= 0, `${JSON.stringify(dest().progress)} ${dest().state} ${dest().why}`);
    if (ok < 0) await shot(`${phase}: not in it`);
    return ok >= 0;
  };
  const over = () => dest().state !== 'running' && !dest().stopping;

  (async () => {
    await sleep(2500);
    sdk.settings.set((s) => ({ ...s, notifications: { ...(s.notifications || {}), dnd: true } }));     // the notices would cover the menu
    sdk.settings.set(sdk.menuBarPatch(sdk.settings.get(), 'backup', true));
    sdk.wm.open('backup', { new: true });
    await sleep(1500);
    const w = (sdk.windows.get() || []).filter((x) => String(x.app || x.id).startsWith('backup')).pop();
    if (w) { sdk.wm.resize(w.id, 1040, 700); sdk.wm.center(w.id); sdk.wm.focus(w.id); }
    await sleep(600);
    // (overdue by five hours: it would begin by itself five minutes after the session does. backup-sched-test does that part, with its own clock)
    await until(() => dest().lastOk > 0, 5000);
    step('it is overdue by hours', dest().lastOk > 0 && dest().lastOk < Date.now() / 1000 - 4 * 3600, JSON.stringify([dest().state, dest().why, dest().lastOk, dest().next]));
    for (const how of ['window', 'bar', 'command']) {
      for (const [phase, line, there, key] of PHASES) {
        if (!await begin(phase, line, there)) { slow(''); await until(over, 20000); continue; }
        await sleep(350);
        const card = key ? t(`backup.card.${key}`) : '';
        if (how === 'window') {
          if (key) step(`${phase}: the window says it`, has(card), card);
          step(`${phase}: never "0 of 0"`, !has(t('backup.bytes', { done: sdk.formatBytes(0), total: sdk.formatBytes(0) })));
          await shot(`${phase}: what it does`);
        }
        let took = -1, said = '';
        const t0 = Date.now();
        if (how === 'window') press(all(t('backup.stop'))[0]);
        else if (how === 'bar') {
          press(icon()); await sleep(450);
          if (key) step(`${phase}: the menu says it`, all(card).length > 0, card);
          await shot(`${phase}: the menu`);
          const s = all(t('backup.item.stop'))[0];
          if (s) press(s); else step(`${phase}: Stop in the menu`, false);
        }
        const t1 = how === 'bar' ? Date.now() : t0;
        if (how === 'command') said = await command('stop');
        if (phase === 'save') {
          await until(() => dest().stopping, 1500);
          await sleep(250);
          step(`${phase}, ${how}: "Stopping…" at once, and why it takes`, has(t('backup.card.stopping')) && has(t('backup.card.stoppingSave')) && dest().stopping, said);
          if (how === 'window') await shot('save: stopping, and why');
          if (how === 'bar') {
            press(icon()); await sleep(450);
            if (!all(t('backup.item.stop')).length) { press(icon()); await sleep(450); }        // (that press was the end of the menu before)
            step('save: the menu says that it is stopping', all(t('backup.card.stopping')).length > 0 && all(t('backup.card.saving')).length > 0 && all(t('backup.item.stop')).length > 0);
            await shot('save: the menu as it stops'); await esc();
          }
          if (how === 'command') step('save, command: it says so', /\d+ ms: \S+… .{20}/.test(said), said);
          await until(over, 12000);
        } else {
          if (how === 'window' && phase === 'large') { await sleep(80); await shot('stopping'); }
          await until(over, 12000);
          took = Date.now() - t1;
          step(`${phase}, ${how}: stopped`, took < 1000 || how === 'command', `${how === 'command' ? said : `${took} ms`}`);
          if (how === 'command') step(`${phase}, command: in a second`, parseInt(said, 10) < 1000, said);
        }
        slow('');
        await sleep(1700);
        const d = dest(), made = d.last.ok === 1;
        step(`${phase}, ${how}: it doesn't begin again`, d.state === 'idle' && d.next > Date.now() / 1000 + 3400, `${d.state}, last ${d.last.ok}, next in ${Math.round(d.next - Date.now() / 1000)} s`);
        if (!made && how === 'window') { step(`${phase}: "Stopped" and the next one`, all(t('backup.state.stopped')).length > 0 && has(t('backup.line.stopped'))); await shot(`${phase}: stopped`); }
        // "Copy everything now" after it: it goes on in the folder there was, and leaves what is old for "clean"
        if (phase !== 'clean') { press(all(t('backup.nowAll'))[0]); await sleep(100); await until(() => dest().state === 'running' || dest().last.when > d.last.when, 4000); await until(over, 20000); step(`${phase}, ${how}: Copy everything now, after it`, dest().last.ok === 1, JSON.stringify(dest().last.error)); }
      }
    }
    // Pause, and going on, in what takes long
    for (const [phase, line, there] of PHASES.slice(0, 4)) {
      if (!await begin(phase, line, there)) { slow(''); await until(over, 20000); continue; }
      await until(() => all(t('backup.pause')).length > 0, 2000);         // the window looks once a second
      const t0 = Date.now();
      press(all(t('backup.pause'))[0]);
      await until(() => dest().state === 'paused', 8000);
      step(`${phase}: paused`, Date.now() - t0 < 1000 && dest().state === 'paused', `${Date.now() - t0} ms`);
      await sleep(400);
      if (phase === 'count' || phase === 'copy') await shot(`${phase}: paused`);
      if (phase === 'count') step('count: paused, and no percentage of what was counted', !has(' %') && !has(sdk.formatBytes(0)));
      const files = dest().progress.files;
      await sleep(600);
      step(`${phase}: nothing goes on`, dest().progress.files === files);
      slow('');
      press(all(t('backup.resume'))[0]);
      await until(() => dest().state !== 'paused', 4000); await until(over, 20000);
      step(`${phase}: and it goes on to its end`, dest().last.ok === 1 && dest().state === 'idle');
    }
    log('done');
  })().catch((e) => { log(`the driver ended: ${e.message} ${e.stack} missing`); log('done'); });
})();
