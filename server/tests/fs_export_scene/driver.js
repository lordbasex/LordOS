// driver.js — goes after the theme bundle in tests/app_scene_headless.sh fs_export_scene: what apps export and record to a disk that takes a
// second and a half to make a file, write to it, rename it or delete it (tests/slowdisk_preload.c, for what is in ~/slow). The helpers
// that fill the files are the real ones (lord-doc, lord-media). The desktop doesn't stand still; a file called off, or refused, or made when
// the session logs out leaves nothing. Run it as
//   SCENE_SERVER=build/lord-server-test SLOW_DISK_MAKE=1 SCENE_PRELOAD=build/slowdisk-preload.so SCENE_END=120 tests/app_scene_headless.sh fs_export_scene OUT default en dark restart
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const { fs, media, pdf, archive } = sdk;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const S = `${fs.home()}/slow`, PNG = `${fs.home()}/in.png`, UNSAVED = '.local/state/lordos/unsaved';
  const names = () => fs.list(S, { hidden: true }).map((e) => `${e.name}:${e.size}`).sort();
  const size = (n) => fs.list(S, { hidden: true }).find((e) => e.name === n)?.size ?? -1;
  let still = 0, last = 0;
  const tick = () => { const n = Date.now(); if (last && n - last - 20 > still) still = n - last - 20; last = n; setTimeout(tick, 20); };
  // runs it; what it gave, how long it took and how long the desktop stood still meanwhile
  const timed = async (what, fn, ok) => {
    still = 0; last = Date.now();
    const t0 = Date.now();
    let r, err = null;
    try { r = await fn(); } catch (e) { err = e; }
    const took = Date.now() - t0;
    await sleep(60);
    step(what, ok(r, err, took) && still < 700, `${took} ms, still ${still} ms${err ? `, ${err.code || err.message}` : ''}`);
    return r;
  };
  const first = async () => {
    fs.mkdir('slow');
    const doc = await sdk.makeTextPdf({ text: 'hello '.repeat(400), title: 'x' });
    await sdk.saveBlob(doc.blob, `${fs.home()}/in.pdf`);
    const img = await sdk.pdfThumb(`${fs.home()}/in.pdf`, { width: 200, height: 260 });
    step('a PDF to work with', !!img);
    fs.write(PNG, new Uint8Array(globalThis.__exportPng).buffer);
    tick();
    await timed('a PDF saved', () => sdk.saveBlob(doc.blob, `${S}/a.pdf`), (r, e, t) => r === true && size('a.pdf') > 500 && t > 1400);
    await timed('and not over another', () => sdk.saveBlob(doc.blob, `${S}/a.pdf`), (r, e) => e?.code === 'fs.exists');
    const d = await pdf.open(`${fs.home()}/in.pdf`);
    await timed('a PDF with its changes', () => d.save(`${S}/d.pdf`), (r, e) => !e && size('d.pdf') > 500);
    d.close();
    await timed('a picture exported', () => media.edit('photos', PNG, `${S}/b.png`, { format: 'png', rotate: 90 }), (r, e, t) => r?.ok && r.path === `${S}/b.png` && size('b.png') > 50 && t > 1400);
    await timed('and not over another', () => media.edit('photos', PNG, `${S}/b.png`, { format: 'png' }), (r) => r && !r.ok);
    await timed('a picture converted', () => sdk.convertImage(PNG, `${S}/c.jpg`, { format: 'jpeg' }), (r, e) => !e && size('c.jpg') > 50);
    await timed('an archive', () => archive.create([PNG], `${S}/z.zip`), (r, e) => !e && size('z.zip') > 50);
    const text = 'some text\n'.repeat(100);
    await fs.writeAsync(`${S}/t.txt`, text);
    await timed('a file read', () => fs.readAsync(`${S}/t.txt`), (r) => r === text);
    const px = await timed('a picture opened', () => media.imageAsync('photos', `${S}/b.png`), (r) => r > 0);
    media.close(px);
    // a recording: its file made first, then "done" with it in its place, then "state" and "closed"
    const said = [];
    const rec = await timed('a recording starts', () => media.screenRecord('screenshots', `${S}/r.mp4`, { fps: 10, hw: 0 }), (r, e, t) => r > 0 && t > 1400);
    const shot = await media.screenshot('screenshots', {});
    await timed('a capture saved', () => media.saveImage(shot, `${S}/shot.png`), (r) => r?.ok && size('shot.png') > 100);
    if (rec) {
      const ended = new Promise((ok) => media.on(rec, (type, d) => { if (type === 'done' || (type === 'state' && d.state === 'done') || type === 'closed') said.push([type, d.ok, size('r.mp4')]); if (type === 'closed') ok(); }));
      media.stop(rec);
      await timed('and ends', () => Promise.race([ended, sleep(12000)]), () => said.map((x) => x[0]).join() === 'done,state,closed' && said[0][1] === true && said[0][2] > 500, JSON.stringify(said));
      media.close(rec);
    }
    // closed while its file is being put in its place: the file stays
    const rec2 = await media.screenRecord('screenshots', `${S}/r2.mp4`, { fps: 10, hw: 0 });
    await sleep(700);
    media.close(rec2);
    await sleep(9000);
    step('a recording closed at once is whole', size('r2.mp4') > 500 && !names().some((n) => /lordos/.test(n)), names().join(' '));
    // called off while its file is being made
    const started = {};
    setTimeout(() => started.cancel(), 300);
    await timed('called off', () => media.edit('photos', PNG, `${S}/off.png`, { format: 'png', started }), (r, e, t) => r && !r.ok && t < 1000);
    await sleep(4500);
    step('and nothing is left of it', !names().some((n) => /off|lordos/.test(n)), names().join(' '));
    // a refused call, with its file made already
    await timed('a file its call refuses', () => fs.intoNewFile(`${S}/no.zip`, 'doc', (file) => lord.doc.arcCreate([`${fs.home()}/none`], file)), (r, e) => !!e);
    await sleep(3500);
    step('is gone again', size('no.zip') === -1);
    // the number stands for its file once, for that kind and no later
    let kept = 0, wrong = null;
    await fs.intoNewFile(`${S}/tk.png`, 'doc', (file) => { kept = file; try { lord.media.edit('photos', PNG, file, {}); } catch (e) { wrong = e.code; } });
    let later = null;
    try { lord.doc.arcCreate([PNG], kept); } catch (e) { later = e.code; }
    step('a number of another kind, or used later, is refused', kept > 0 && !!wrong && !!later, `${wrong} ${later}`);
    await sleep(3500);
    step('and its file is gone', size('tk.png') === -1);
    // whose it is: what an AI agent's run asked for is answered as the agent's, and so are its promises, whatever came between; the
    // person's is answered as any callback, never as more. An agent can't have a file made for Passwords or for Cloud's recovery kit
    const as = (origin, fn) => new Promise((ok) => setTimeout(() => { lord.__testOriginSet(origin); ok({ v: fn() }); }, 1));
    const seen = {}, wait = [];
    const ask = (who, n) => { const at = {}; seen[who + n] = at; wait.push(fs.intoNewFile(`${S}/${who}${n}`, 'doc', () => { at.call = lord.__testOrigin(); }).then(() => { at.then = lord.__testOrigin(); })); };
    const refusals = [];
    await as(2, () => { ask('agent', 1); for (const k of ['vault', 'kit']) { try { lord.fs.createAsync(`${S}/${k}`, k); refusals.push('made'); } catch (e) { refusals.push(e.code); } } });
    await as(0, () => ask('person', 1));
    await as(2, () => { ask('agent', 2); fs.readAsync(`${S}/t.txt`).then(() => { seen.read = lord.__testOrigin(); }); });
    await as(0, () => ask('person', 2));
    await Promise.all(wait);
    step('an answer runs as whoever asked', seen.read === 2 && ['agent1', 'agent2'].every((k) => seen[k].call === 2 && seen[k].then === 2) && ['person1', 'person2'].every((k) => seen[k].call === 1 && seen[k].then === 1), JSON.stringify(seen));
    step("and an agent's never makes a file for Passwords or a recovery kit", refusals.join() === 'hands.refused,hands.refused', refusals.join());
    let no = '';
    as(2, () => media.screenRecord('screenshots', `${S}/agent.mp4`, { fps: 10, hw: 0 }).then((id) => { no = `started ${id}`; }, (e) => { no = e.code || e.message; }));
    // (not awaited: what follows an agent's step stays the agent's, and it can't log out)
    for (let i = 0; i < 60 && !no; i++) await sleep(250);
    await sleep(5000);
    step("nor starts a recording: refused after its file was made too, and nothing is left", no === 'hands.refused' && !names().some((x) => /agent\.mp4|lordos/.test(x)), `${no} ${names().join(' ')}`);
    // logging out with files being made
    for (const x of ['.local', '.local/state', '.local/state/lordos']) { try { fs.mkdir(x); } catch (e) { /* there */ } }
    media.edit('photos', PNG, `${S}/end.png`, { format: 'png' });
    archive.create([PNG], `${S}/end.zip`).catch(() => {});
    sdk.saveBlob(doc.blob, `${S}/end.pdf`).catch(() => {});
    log('done');
    lord.quit();
  };
  const second = async () => {
    step('a log out leaves no half file, and what was being written whole', !names().some((n) => /^end.*:0$|lordos/.test(n)) && size('end.pdf') > 500, names().join(' '));
    step('nothing is told as lost', !fs.stat || (() => { try { return !fs.read(UNSAVED).trim(); } catch (e) { return true; } })());
    log('done');
  };
  (async () => {
    await sleep(2500);
    try { await (globalThis.SCENE_RESTART ? second() : first()); } catch (e) { log(`the scene ran missing (${e.message})`); log('done'); }
  })();
})();
