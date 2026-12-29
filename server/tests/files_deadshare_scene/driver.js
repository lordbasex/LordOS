// driver.js — goes after the theme bundle in tests/files_deadshare.sh (GitHub #698): Files on a share whose computer went to
// sleep without closing anything (tests/stuckfs.c: /media/$USER/Images, asleep while /media/$USER/asleep is there), in the
// steps of the report: the share, a folder of this computer, the other one asleep, the share again. A timer every 20 ms says
// how long the desktop stood still. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const { fs } = sdk;
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const textId = (label) => { let best = null; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); const b = id && box(id); if (b && b[3] <= 40 && (!best || id > best)) best = id; } return best; };
  const click = (label) => { const id = textId(label); if (!id) return false; const b = box(id), p = [b[0] + b[2] / 2, b[1] + b[3] / 2]; for (const t of ['move', 'down', 'up']) globalThis.__lordEvent(t, id, ...p, 0); return true; };
  const M = `/media/${lord.system.info().user}/Images`, CTL = `${M.slice(0, M.lastIndexOf('/'))}/asleep`;
  let still = 0, last = 0;
  const tick = () => { const n = Date.now(); if (last && n - last - 20 > still) still = n - last - 20; last = n; setTimeout(tick, 20); };
  // most: 300 ms; more for the 400 of a call that waits for its answer (fsops.h FSFAR_UI_MS) and what a busy machine adds
  const measure = async (what, ms, fn, most = 300) => { still = 0; const r = fn(); await sleep(ms); step(`${what}: the desktop never stops`, still < most, `stood still ${still} ms`); return r; };
  let n = 0;
  const shot = async (name) => {
    n++;
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  (async () => {
    await sleep(3000);
    setTimeout(tick, 20);
    // the answer on a worker is the same as the one on this thread, the marks of a file from a Machines guest too
    const plain = (o) => JSON.stringify(Object.keys(o).filter((k) => k !== 'atime').sort().map((k) => [k, o[k]]));
    let marks = 0;
    for (const f of ['marked.txt', 'link', 'Documents']) {
      const a = lord.fs.stat(`${fs.home()}/${f}`), b = await fs.statAsync(`${fs.home()}/${f}`);
      if (a.quarantine && b.quarantine && a.fromMachine === 'Windows 11') marks++;
      step(`stat and statAsync say the same of ${f}`, plain(a) === plain(b), plain(a) === plain(b) ? '' : `${plain(a)} / ${plain(b)}`);
    }
    step('with the mark of a file that a machine sent', marks === 1);

    const has = (label) => !!textId(label);
    const until = async (ok, ms) => { const t = Date.now(); while (!ok() && Date.now() - t < ms) await sleep(50); return ok() ? Date.now() - t : -1; };
    const L = globalThis.L_files, say = (k) => L[k].replace('{name}', 'Images');
    const TRYING = say('reach.trying'), GONE = say('reach.gone'), AGAIN = L['reach.again'];
    sdk.wm.open('files', { new: true, args: { path: fs.home(), nonce: Date.now() } });
    await sleep(2500);
    click('Images');
    await sleep(4000);
    await shot('share');
    step('the share is browsed', has('pic-1.png'));
    step('a folder of this computer', click('Home'));
    await sleep(5000);

    // its computer goes to sleep for 16 s
    fs.write(CTL, '16000');
    const slept = Date.now();
    await sleep(1500);
    let said = -1;
    await measure('the share again, its computer asleep', 1200, () => { click('Images'); until(() => has(TRYING), 1100).then((ms) => { said = ms; }); });
    step('it says at once that it is trying', said >= 0 && said < 1000, `${said} ms`);
    await shot('trying');
    const gone = await until(() => has(GONE), 9000);
    step("then that it can't be reached", gone >= 0, `${Date.now() - slept - 1500} ms after the click`);
    step('and not what was in it', !has('pic-1.png'));
    await shot('gone');
    await measure('Try Again', 1500, () => { step('Try Again is there', click(AGAIN)); until(() => has(TRYING), 500).then((ms) => step('Try Again says that it is trying', ms >= 0)); });
    await measure('this computer is used meanwhile', 1500, () => click('Home'));
    step('its folder is listed', has('Documents'));
    click('Images');
    const back = await until(() => has('pic-1.png'), 20000);
    step('it comes back by itself', back >= 0 && Date.now() - slept < 16000 + 9000, `${Date.now() - slept - 16000} ms after that computer`);
    await sleep(1500);
    await shot('back');

    // a Linux app's Save dialog: on a link of the home folder that leads there (it offers no share: filepickermodel.js startFolder), and in a folder
    // below it. What its own page says has the name of the folder: Files behind it is on this computer
    click('Home');
    await sleep(1500);
    const t = sdk.t, chosen = []; { const real = lord.portal.chosen; lord.portal.chosen = (id, paths) => { if (id >= 98) { chosen.push(paths); setTimeout(() => globalThis.__lordHw('portal-file', null), 0); return true; } return real(id, paths); }; }
    let nth = 97;
    const dialog = async (folder) => { globalThis.__lordHw('portal-file', { id: ++nth, app: 'test', mode: 'save', title: 'Save here', name: 'pic-1.png', folder, patterns: [] }); await sleep(2000); };
    const none = () => !chosen.some((p) => p && p.length);
    const SAVE = t('shell.picker.save'), named = (k, name) => t(`files.reach.${k}`, { name });
    await dialog(`${fs.home()}/far`);
    step('the dialog lists the link', has('pic-2.png') && has(SAVE));
    fs.write(CTL, '24000');
    await sleep(1500);
    await measure('Save in the dialog with nobody answering', 1500, () => click(SAVE));
    const why = await until(() => has(t('errors.share.notResponding')), 6000);
    step('nothing was chosen, and why is said', why >= 0 && none() && !has(t('shell.picker.replace')));
    await shot('dialog');
    await measure('the link listed again', 1200, () => click(t('files.col.size')), 700);       // this listing is made for an answer
    const lost = await until(() => has(named('gone', 'far')), 9000);
    step("the dialog says that the link can't be reached", lost >= 0 && !has('pic-2.png'));
    await shot('dialog-gone');
    let asks = -1;
    await measure('Try Again in the dialog', 1000, () => { click(AGAIN); until(() => has(named('trying', 'far')), 900).then((ms) => { asks = ms; }); });
    step('Try Again in the dialog says that it is trying', asks >= 0);
    step('the dialog comes back by itself', await until(() => has('pic-2.png'), 30000) >= 0);
    click(SAVE);
    step('once it answers it asks before replacing', await until(() => has(t('shell.picker.replace')), 4000) >= 0 && none());
    click(t('shell.picker.cancel'));
    await sleep(800);
    step('Cancel closes the dialog', !has(SAVE) && none());

    await dialog(`${fs.home()}/far`);
    step('the dialog lists the link again', has('pic-2.png') && has('Trips'));
    fs.write(CTL, '12000');
    await sleep(1500);
    await measure('a folder of the share in the dialog', 1500, () => { click('Trips'); click('Trips'); }, 700);
    step('the dialog says at once that it is trying', has(named('trying', 'Trips')) || has(named('gone', 'Trips')));
    step("and then that it can't be reached", await until(() => has(named('gone', 'Trips')), 9000) >= 0);
    await measure('Save there, and then Cancel', 700, () => { click(SAVE); setTimeout(() => click(t('shell.picker.cancel')), 100); });
    step('the dialog is closed', !has(SAVE));
    await sleep(14000);
    step('and nothing is chosen when that computer answers', none());

    // Cancel, a second window, closing one and the end of the session, all with it asleep for good
    click('Home');
    await sleep(4000);
    fs.write(CTL, '600000');
    await sleep(1500);
    await measure('asleep again', 900, () => click('Images'));
    step('Cancel is there', click(L.cancel));
    await sleep(400);
    step('Cancel goes back', has('Documents') && !has(TRYING));
    await measure('every synchronous call', 6000, () => {
      let slow = 0;
      try { const a = Date.now(); try { lord.fs.stat(`${fs.home()}/far`); } finally { slow = Date.now() - a; } } catch (e) { /* the link itself */ }
      for (const f of ['stat', 'list', 'read', 'free', 'du', 'mkdir', 'trash']) {
        const t = Date.now();
        try { lord.fs[f](f === 'mkdir' ? `${M}/new` : f === 'read' || f === 'trash' ? `${M}/notes.txt` : M); } catch (e) { /* share.notResponding */ }
        slow = Math.max(slow, Date.now() - t);
      }
      step('no call waits longer than its limit', slow < 700, `${slow} ms`);
      still = 0; last = 0;
    });
    await measure('its window closed while it tries', 1500, () => { click('Images'); setTimeout(() => { for (const x of sdk.windows.get() || []) sdk.wm.close(x.id); }, 200); });
    step('and it is closed', !(sdk.windows.get() || []).some((x) => x.app === 'files'));
    log('done');
    sdk.session.quit();
  })();
})();
