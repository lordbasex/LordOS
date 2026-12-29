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
  // most: 300 ms, or the 400 of a call that was made for an answer (fsops.h FSFAR_UI_MS) and what a busy machine adds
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

    // a Linux app's Save dialog on it, by a link of the home folder (it doesn't list shares), and then it goes to sleep
    const t = sdk.t, chosen = []; { const real = lord.portal.chosen; lord.portal.chosen = (id, paths) => { if (id === 98) { chosen.push(paths); return true; } return real(id, paths); }; }
    globalThis.__lordHw('portal-file', { id: 98, app: 'test', mode: 'save', title: 'Save here', name: 'pic-1.png', folder: `${fs.home()}/far`, patterns: [] });
    await sleep(1500);
    step('the dialog lists it', has('pic-2.png') && has(t('shell.picker.save')));
    fs.write(CTL, '9000');
    await sleep(1500);
    await measure('Save in the dialog with nobody answering', 1500, () => click(t('shell.picker.save')), 700);
    step('nothing was chosen, and why is said', !chosen.length && !has(t('shell.picker.replace')) && has(t('errors.share.notResponding')));
    await shot('dialog');
    await sleep(9000);
    click(t('shell.picker.save'));
    await sleep(1000);
    step('once it answers it asks before replacing', !chosen.length && has(t('shell.picker.replace')));
    globalThis.__lordHw('portal-file', null);
    await sleep(500);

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
