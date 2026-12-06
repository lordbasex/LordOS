// driver.js — goes after the theme bundle in tests/app_scene_headless.sh desk_icons_scene: the desktop's icons
// (sdk/deskicons.jsx), drawn by the theme or, in a theme that doesn't draw them, mounted through a widget type, driven the way a mouse and a keyboard do:
// the Desktop folder's files and the places are drawn, a U+202E name is shown without the override, a .desktop of no
// installed app is a plain file that never runs, a click selects and takes the keyboard, typing and arrows move the
// selection, F2 renames on disk, the empty-space menu makes a folder, Delete moves to the Trash, the rubber band
// selects, the extra large size brings the "more" tile, and a window opened takes the keyboard back. Lines start with
// "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const React = globalThis.__lordos.require('react');
  const P = globalThis.__appScene;
  const F = globalThis.L_files || {};
  const S = globalThis.L_shell || {};
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textId = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const key = (code, k, ch = '', flags = 0) => { globalThis.__lordKey(code, 1, k, ch, ch, flags); globalThis.__lordKey(code, 0, k, '', '', flags); };
  const exists = (p) => { try { return !!lord.fs.stat(p); } catch (e) { return false; } };
  const sel = () => sdk.deskSelection.get().keys;
  const center = (id) => { const b = box(id); return [b[0] + b[2] / 2, b[1] + b[3] / 2]; };
  const click = async (id, button = 0) => {
    if (!id) return;
    const [x, y] = center(id);
    ev('move', id, x, y); ev('down', id, x, y, button); ev('up', id, x, y, button);
    await sleep(350);
  };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };

  (async () => {
    await sleep(2500);
    const home = lord.fs.home();
    const desk = `${home}/Desktop`;
    sdk.setDeskIconsPrefs({ on: true, places: { home: true, trash: true } });
    await sleep(2500);
    // a theme that draws the icons itself (Lord Flow) needs no second copy; otherwise they are mounted through a widget type
    if (!textId('notes.txt')) {
      sdk.registerWidgetType('dicons', () => React.createElement(sdk.DesktopIcons, {}));
      sdk.setWidgets('dicons', [{ id: 'one', x: 0, y: 0, w: 0, h: 0 }]);
      await sleep(3000);
    }

    const notes = textId('notes.txt');
    step('a file of the Desktop folder is drawn', !!notes);
    step('a folder is drawn', !!textId('Photos'));
    step('the U+202E name is drawn without the override', !!textId('invoicefdp.exe') && !textId('invoice‮fdp.exe'));
    step('a .desktop of no installed app is a plain file', !!textId('evil.desktop'));
    step('dot files are left out', !textId('.hidden'));
    step('places: Home and Trash', !!textId(S['deskIcons.place.home']) && !!textId(S['deskIcons.place.trash']));
    await shot('icons');

    await click(notes);
    step('a click selects', sel().join() === 'notes.txt', sel().join());
    step('the desktop has the keyboard', sdk.desktopFocus.get() === true);
    key(25, 'p', 'p');
    await sleep(300);
    step('typing selects by name', sel().join() === 'Photos', sel().join());
    key(108, 'ArrowDown');
    await sleep(300);
    step('an arrow moves the selection', sel().length === 1 && sel()[0] !== 'Photos', sel().join());

    // F2 renames: the field starts with the name up to its extension selected (sdk/filenames.js renameSelection, as
    // Files), so typing "memo" makes memo.txt
    await click(textId('notes.txt'));
    step('the note is selected before F2', sel().join() === 'notes.txt', sel().join());
    key(60, 'F2');
    await sleep(600);
    step('F2 opens the rename field', sdk.hasTextFocus());
    // one key at a time, as a person types: the field's value comes back through React between two keys
    for (const ch of 'memo') { globalThis.__lordKey(30, 1, ch, ch, ch, 0); await sleep(8); globalThis.__lordKey(30, 0, ch, '', '', 0); await sleep(8); }
    await sleep(200);
    key(28, 'Enter');
    await sleep(1800);
    step('F2 renames on disk', exists(`${desk}/memo.txt`) && !exists(`${desk}/notes.txt`));
    step('the renamed icon is drawn', !!textId('memo.txt'));

    // the empty space's menu: New Folder
    const memo = textId('memo.txt') || textId('Photos');
    // the desktop's own node: the first one up from the icon that is wider than a few icons
    let catcher = memo;
    while (catcher && !(box(catcher) && box(catcher)[2] > 500)) catcher = P.parent.get(catcher);
    const cb = catcher ? box(catcher) : null;
    if (cb) {
      const x = cb[0] + cb[2] - 40, y = cb[1] + cb[3] - 40;
      ev('move', catcher, x, y); ev('down', catcher, x, y, 2); ev('up', catcher, x, y, 2);
      await sleep(600);
    }
    const nf = textId(F['menu.newFolder']);
    step('the empty-space menu opens', !!nf);
    await shot('menu');
    if (nf) await click(nf);
    await sleep(1800);
    step('New Folder makes a folder', exists(`${desk}/${F.newFolder}`));
    key(1, 'Escape');
    await sleep(400);

    await click(textId('memo.txt'));
    key(111, 'Delete');
    await sleep(1800);
    step('Delete moves it to the Trash', !exists(`${desk}/memo.txt`));

    // the rubber band from the end corner over everything
    if (cb) {
      const a = [cb[0] + cb[2] - 6, cb[1] + cb[3] - 6], b = [cb[0] + 6, cb[1] + 6];
      ev('move', catcher, ...a); ev('down', catcher, ...a);
      for (let i = 1; i <= 8; i++) { ev('move', catcher, a[0] + (b[0] - a[0]) * i / 8, a[1] + (b[1] - a[1]) * i / 8); await sleep(40); }
      await sleep(300);
      await shot('band');
      ev('up', catcher, ...b);
      await sleep(400);
      step('the rubber band selects', sel().length > 10, `${sel().length} selected`);
    } else step('the rubber band selects', false, 'no desktop');

    sdk.setDeskIconsPrefs({ size: 'xl' });
    await sleep(1500);
    step('the more tile shows', !!textId(S['deskIcons.moreHint']));
    await shot('extra large');

    sdk.wm.open('settings', { args: { section: 'dock', nonce: Date.now() } });
    await sleep(3000);
    step('a window opened takes the keyboard back', sdk.desktopFocus.get() === false);
    step('Settings shows Desktop Icons', !!textId(sdk.t('settings.deskIcons.title')));
    await shot('settings');
    step('nothing in the Desktop folder ran', !exists(`${home}/RAN`));
    log('done');
  })();
})();
