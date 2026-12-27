// driver.js — goes after the theme bundle in tests/app_scene_headless.sh files_conflict_headless_scene (#263): Files asks
// when a pasted name is already taken, in a real lord-server. Src's notes.txt and Pics are copied (Ctrl+A, Ctrl+C) and
// pasted into Dest (Ctrl+V), which has both: the dialog for Pics (Merge offered, "Do the same" shown), Merge, then the
// dialog for Pics/1.png, Replace, then notes.txt, Replace. On disk afterwards: Dest's notes.txt and Pics/1.png are the
// new ones, Pics/2.png came in, and the two old ones are in the Trash. Screenshots of each dialog. Lines start with
// "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textId = (label) => { let best = null; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); const b = id && box(id); if (b && b[3] <= 60 && (!best || id > best)) best = id; } return best; };
  const shown = (label) => !!textId(label);
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const ctrlKey = async (k) => {
    globalThis.__lordKey(29, 1, 'Control', '', '', 2);
    globalThis.__lordKey(30, 1, k, k, k, 2); await sleep(30); globalThis.__lordKey(30, 0, k, '', '', 2);
    globalThis.__lordKey(29, 0, 'Control', '', '', 0); await sleep(600);
  };
  const center = (id) => { const b = box(id); return [b[0] + b[2] / 2, b[1] + b[3] / 2]; };
  const click = async (id) => { const p = center(id); ev('move', id, ...p); ev('down', id, ...p); ev('up', id, ...p); await sleep(900); };
  const read = (p) => { try { return String(lord.fs.read(p, 'text')).trim(); } catch (e) { return `(${e.message})`; } };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const files = () => (sdk.windows.get() || []).filter((w) => w.app === 'files' || String(w.id).startsWith('files'));
  const open = async (dir) => {
    for (const x of sdk.windows.get() || []) sdk.wm.close(x.id);
    await sleep(800);
    sdk.wm.open('files', { new: true, args: { path: `${lord.fs.home()}/${dir}`, view: 'icons', nonce: Date.now() } });
    await sleep(2500);
    const w = files().pop();
    if (w) { sdk.wm.resize(w.id, 900, 600); sdk.wm.center(w.id); sdk.wm.focus(w.id); }
    await sleep(1500);
    return w;
  };
  const T = (k, v) => sdk.t(k, v);
  (async () => {
    await sleep(2500);
    const H = lord.fs.home();
    await open('Src');
    await click(textId('notes.txt'));
    await ctrlKey('a');
    await ctrlKey('c');
    await open('Dest');
    await click(textId('notes.txt'));          // the window has the keys
    await ctrlKey('v');
    const title1 = T('files.conflict.title', { name: 'Pics', folder: 'Dest' });
    step('a pasted folder whose name is taken asks', shown(title1), title1);
    step('the folder is offered Merge, Replace, Keep Both and Skip, and "Do the same"',
      ['files.conflict.merge', 'files.conflict.replace', 'files.conflict.keepBoth', 'files.conflict.skip', 'files.conflict.all'].every((k) => shown(T(k))));
    await shot('folder-conflict');
    await click(textId(T('files.conflict.merge')));
    const title2 = T('files.conflict.title', { name: '1.png', folder: 'Pics' });
    step('Merge asks again for a name both folders have', shown(title2) && !shown(T('files.conflict.merge')), title2);
    await shot('inner-conflict');
    await click(textId(T('files.conflict.replace')));
    const title3 = T('files.conflict.title', { name: 'notes.txt', folder: 'Dest' });
    step('then the file', shown(title3), title3);
    await shot('file-conflict');
    await click(textId(T('files.conflict.replace')));
    await sleep(2500);
    step('the dialog is gone', !shown(title3));
    step('Replace: notes.txt is the new one', read(`${H}/Dest/notes.txt`) === 'new', read(`${H}/Dest/notes.txt`));
    step('Merge + Replace: Pics/1.png is the new one, 2.png came in', read(`${H}/Dest/Pics/1.png`) === 'new' && read(`${H}/Dest/Pics/2.png`) === 'new');
    let trash = [];
    try { trash = lord.fs.trashList().map((x) => x.name); } catch (e) { trash = [`(${e.message})`]; }
    step('the replaced items are in the Trash, not deleted', trash.includes('notes.txt') && trash.includes('1.png'), trash.join(' '));
    let names = [];
    try { names = lord.fs.list(`${H}/Dest`).map((x) => x.name).sort(); } catch (e) { names = [e.message]; }
    step('no renamed copies', names.join(' ') === 'Pics notes.txt', names.join(' '));
    await shot('after');
    log('done');
  })();
})();
