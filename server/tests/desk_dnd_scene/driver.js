// driver.js — goes after the theme bundle in tests/app_scene_headless.sh desk_dnd_scene: drag and drop on the desktop's
// icons (sdk/deskicons.jsx, deskiconsmodel.js deskDropAction), driven the way a mouse does. An icon moved to another cell
// (arranged by hand) stays there; an icon dropped on a folder icon moves into it; dragged out over a Linux window it is
// offered through wayland.dragFiles and the drag ended at the release; dropped on a LordOS app that takes files its
// onFilesDrop gets the path (onFilesOver while over it); dropped on a dropTrash node it goes to the Trash; dropped on a
// dropPath node it moves there; a file dragged from a real Files window lands in the Desktop folder; a Linux app's file
// released over the desktop (GitHub #188: Thunderbird's message, kept outside the home) is claimed with takeDrop and
// copied as .eml, into a folder icon too; over the Trash place it isn't claimed; a link from outside the home is refused.
// The compositor's side (lord.wayland.dragFiles, dragTaken, takeDrop, droppedFiles) is stood in for here, since a
// headless server has no Linux app: the copy itself is lord-server's real lord.fs.copy. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const React = globalThis.__lordos.require('react');
  const h = React.createElement;
  const P = globalThis.__appScene;
  const S = globalThis.L_shell || {};
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textId = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const exists = (p) => { try { return !!lord.fs.stat(p); } catch (e) { return false; } };
  const center = (id) => { const b = box(id); return [b[0] + b[2] / 2, b[1] + b[3] / 2]; };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(400);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  // press on a node, move in steps to (tx, ty) over node `over` (0: no node, as over a Linux window), then release
  const drag = async (fromId, over, tx, ty, during) => {
    const [x, y] = center(fromId);
    ev('move', fromId, x, y); ev('down', fromId, x, y);
    for (let i = 1; i <= 6; i++) { ev('move', i < 3 ? fromId : over, x + (tx - x) * i / 6, y + (ty - y) * i / 6); await sleep(30); }
    await sleep(120);
    if (during) await during();
    ev('up', over, tx, ty);
    await sleep(1500);
  };

  // the compositor stood in for
  // (lord.wayland's functions may be read-only properties: replaced with defineProperty, put back at the end)
  const W = lord.wayland;
  const real = { dragFiles: W.dragFiles, dragTaken: W.dragTaken, takeDrop: W.takeDrop, droppedFiles: W.droppedFiles };
  const stub = (name, fn) => {
    try { Object.defineProperty(W, name, { value: fn, writable: true, configurable: true }); } catch (e) { log(`stub ${name} failed: ${e}`); }
  };
  const offered = [];
  let agreed = '', takes = 0, dropped = [];
  stub('dragFiles', (paths) => { offered.push(paths ? [...paths] : null); return !!paths; });
  stub('dragTaken', () => agreed);
  stub('takeDrop', () => { takes++; return true; });
  stub('droppedFiles', () => dropped);
  // a Linux app's drag released at (x, y) over node `id`: the UI sees the release, then lord-server's 'filesdrop'
  const linuxDrop = async (id, x, y, paths) => {
    dropped = paths;
    ev('move', id, x, y); ev('up', id, x, y);
    await sleep(50);
    globalThis.__lordWayland(0, 'filesdrop');
    await sleep(1500);
  };

  (async () => {
    log('start');
    await sleep(2500);
    const home = lord.fs.home();
    const desk = `${home}/Desktop`;
    const outside = `${home.replace(/\/[^/]*$/, "")}/dnd_file`;
    sdk.setDeskIconsPrefs({ on: true, places: { home: true, trash: true }, arrange: 'manual' });
    // LordOS targets as other apps draw them: one that takes files, a Trash, a folder (Files' views carry dropPath)
    const got = { drop: [], over: [] };
    const target = (label, props) => ({ widget }) => h(sdk.View, { ...props,
      style: { position: 'absolute', left: widget.x, top: widget.y, width: widget.w, height: widget.h, backgroundColor: '#334', alignItems: 'center', justifyContent: 'center' } },
    h(sdk.Text, { style: { color: '#fff', fontSize: 14 } }, label));
    sdk.registerWidgetType('dicons', () => h(sdk.DesktopIcons, {}));
    sdk.registerWidgetType('ztakes', target('TAKES-FILES', { onFilesDrop: (paths) => got.drop.push(paths), onFilesOver: (paths) => got.over.push(paths) }));
    sdk.registerWidgetType('ztrash', target('TRASH-HERE', { dropTrash: true }));
    sdk.registerWidgetType('zdir', target('DIR-HERE', { dropPath: `${home}/Docs` }));
    // a theme that draws the icons itself (Lord Flow, Lord Classic) needs no second copy; otherwise a widget type
    // mounts them
    await sleep(2500);
    if (!textId('a.txt')) sdk.setWidgets('dicons', [{ id: 'one', x: 0, y: 0, w: 0, h: 0 }]);
    sdk.setWidgets('ztakes', [{ id: 't', x: 1040, y: 120, w: 200, h: 90 }]);
    sdk.setWidgets('ztrash', [{ id: 't', x: 1040, y: 240, w: 200, h: 90 }]);
    sdk.setWidgets('zdir', [{ id: 't', x: 1040, y: 360, w: 200, h: 90 }]);
    await sleep(3000);

    step('the icons are drawn', !!textId('a.txt') && !!textId('Photos') && !!textId('Inbox'));
    let catcher = textId('a.txt');
    while (catcher && !(box(catcher) && box(catcher)[2] > 500)) catcher = P.parent.get(catcher);
    const cb = catcher ? box(catcher) : [0, 0, 1280, 800];
    step('the desktop node is found', !!catcher);
    const empty = [cb[0] + 640, cb[1] + cb[3] - 120];                 // no icon, no window, no widget there

    // ---- moved on the grid (arranged by hand) ----
    await drag(textId('a.txt'), catcher, empty[0], empty[1]);
    const cells = sdk.deskIconsPrefs().cells;
    const saved = Object.values(cells).some((m) => m && m['a.txt']);
    const ab = textId('a.txt') ? box(textId('a.txt')) : null;
    step('an icon moved by hand keeps its cell', saved && !!ab && Math.abs(ab[0] + ab[2] / 2 - empty[0]) < 120 && Math.abs(ab[1] - empty[1]) < 140,
      ab ? `${Math.round(ab[0])},${Math.round(ab[1])}` : 'gone');
    await shot('moved');

    // ---- onto a folder icon ----
    const ph = textId('Photos');
    await drag(textId('b.txt'), ph, ...center(ph));
    step('dropped on a folder icon it moves in', exists(`${desk}/Photos/b.txt`) && !exists(`${desk}/b.txt`));

    // ---- out over a Linux window: offered at the start, ended at the release ----
    step('every drag of files offers them (the first one too)', offered.length >= 2 && JSON.stringify(offered[0]) === JSON.stringify([`${desk}/a.txt`]));
    offered.length = 0;
    agreed = 'copy';
    let sawPlus = false;
    await drag(textId('c.txt'), 0, cb[0] + 900, cb[1] + 650, async () => { sawPlus = !!sdk.deskIconDrag.get()?.takes; });
    agreed = '';
    step('a Linux window is offered the file', offered.length >= 2 && JSON.stringify(offered[0]) === JSON.stringify([`${desk}/c.txt`]), JSON.stringify(offered[0]));
    step('the drag is ended at the release', offered[offered.length - 1] === null);
    step('the ghost shows the window takes it', sawPlus);
    step('a file given to a Linux app stays', exists(`${desk}/c.txt`));
    const before = offered.length;

    // ---- onto a LordOS app that takes files ----
    const tk = textId('TAKES-FILES');
    sawPlus = false;
    await drag(textId('d.txt'), tk, ...center(tk), async () => { sawPlus = !!sdk.deskIconDrag.get()?.takes; });
    step('an app that takes files gets the path', got.drop.length === 1 && got.drop[0][0] === `${desk}/d.txt`, JSON.stringify(got.drop));
    step('the app is told while the drag is over it', got.over.some((x) => Array.isArray(x)) && got.over[got.over.length - 1] === null);
    step('the ghost shows an app takes it', sawPlus);
    step('the next drag offers its own files', offered.length > before && JSON.stringify(offered[before]) === JSON.stringify([`${desk}/d.txt`]));

    // ---- onto a Trash (the Dock's carries dropTrash) ----
    const tr = textId('TRASH-HERE');
    await drag(textId('e.txt'), tr, ...center(tr));
    step('dropped on a Trash it is trashed', !exists(`${desk}/e.txt`));

    // ---- onto a folder of another view (dropPath) ----
    const dr = textId('DIR-HERE');
    await drag(textId('f.txt'), dr, ...center(dr));
    step('dropped on a dropPath folder it moves there', exists(`${home}/Docs/f.txt`) && !exists(`${desk}/f.txt`));
    await shot('dropped');

    // ---- from a real Files window to the desktop ----
    sdk.wm.open('files', { new: true, args: { path: `${home}/Docs`, nonce: Date.now() } });
    await sleep(3000);
    const rep = textId('report.txt');
    step('Files shows the folder', !!rep);
    if (rep) {
      const [x, y] = center(rep);
      ev('move', rep, x, y); ev('down', rep, x, y);
      for (let i = 1; i <= 8; i++) { ev('move', i < 3 ? rep : catcher, x + (empty[0] + 100 - x) * i / 8, y + (empty[1] - 60 - y) * i / 8); await sleep(30); }
      ev('up', catcher, empty[0] + 100, empty[1] - 60);
      await sleep(2000);
    }
    step('a file from Files lands on the desktop', exists(`${desk}/report.txt`) && !exists(`${home}/Docs/report.txt`));
    for (const w of sdk.windows.get()) if (sdk.appIdOf(w.id) === 'files') sdk.wm.close(w.id, true);
    await sleep(800);

    // ---- from a Linux app (GitHub #188): a mail message kept outside the home ----
    const eml = `${outside}/Meeting notes.eml`;
    takes = 0;
    await linuxDrop(catcher, empty[0] - 200, empty[1] - 200, [eml]);
    step('a Linux app\'s drop on the desktop is claimed', takes === 1, `${takes}`);
    step('the message is saved on the desktop as .eml', exists(`${desk}/Meeting notes.eml`));
    step('the message is copied, not moved', exists(eml));
    let content = '';
    try { content = lord.fs.read(`${desk}/Meeting notes.eml`); } catch (e) { content = ''; }
    step('the saved message is the same', content.includes('Subject: Meeting notes'));
    await sleep(800);
    step('the message is drawn', !!textId('Meeting notes.eml'));
    await shot('eml');

    const ib = textId('Inbox');
    await linuxDrop(ib, ...center(ib), [eml]);
    step('a Linux app\'s drop on a folder icon goes in', exists(`${desk}/Inbox/Meeting notes.eml`));

    takes = 0;
    const tp = textId(S['deskIcons.place.trash']);
    if (tp) await linuxDrop(tp, ...center(tp), [eml]);
    step('over the Trash place it is not claimed', !!tp && takes === 0, `${takes}`);

    await linuxDrop(catcher, empty[0] - 300, empty[1] - 100, [`${outside}/evil.eml`]);
    step('a link from outside the home is refused', !exists(`${desk}/evil.eml`));

    // over a window, the desktop doesn't claim it
    sdk.wm.open('settings', { args: { section: 'dock', nonce: Date.now() } });
    await sleep(2500);
    takes = 0;
    const st = textId(sdk.t('settings.deskIcons.title'));
    if (st) await linuxDrop(st, ...center(st), [eml]);
    step('over a window the desktop does not claim it', !!st && takes === 0, `${takes}`);

    for (const [k, fn] of Object.entries(real)) stub(k, fn);
    log('done');
  })().catch((e) => log(`failed: ${e} ${e && e.stack}`));
})();
