// driver.js — goes after the theme bundle in tests/app_scene_headless.sh desk_icons_all_scene: the same checks of the
// desktop icons (sdk/deskicons.jsx) in every theme that draws them (default, classic, workspaces, luna), in a left to
// right and a right to left language. The icons are turned on (Workspaces has them off by
// default); a widget sits at the start corner, where the first icons would go. Checks: the Desktop folder is drawn
// (an Arabic name too), no icon overlaps the widget or another icon, every icon is inside the theme's work area, F2
// renames on disk, a double click on a folder opens it in Files and on a note opens it in an app, and a .desktop file
// in the Desktop folder never runs. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const React = globalThis.__lordos.require('react');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textId = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const key = (code, k, ch = '', flags = 0) => { globalThis.__lordKey(code, 1, k, ch, ch, flags); globalThis.__lordKey(code, 0, k, '', '', flags); };
  const exists = (p) => { try { return !!lord.fs.stat(p); } catch (e) { return false; } };
  const sel = () => sdk.deskSelection.get().keys;
  const meet = (a, b) => a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
  const center = (id) => { const b = box(id); return [b[0] + b[2] / 2, b[1] + b[3] / 2]; };
  const click = async (id, wait = 350) => {
    if (!id) return;
    const [x, y] = center(id);
    ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y);
    await sleep(wait);
  };
  const dbl = async (id) => {
    if (!id) return;
    const [x, y] = center(id);
    ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); ev('down', id, x, y); ev('up', id, x, y);
    await sleep(2500);
  };
  // an icon's box: its name's label, two levels up (Text → label → the icon)
  const iconBox = (name) => {
    const t = textId(name);
    const icon = t && P.parent.get(P.parent.get(t));
    const b = icon && box(icon);
    return b ? { name, x: b[0], y: b[1], w: b[2], h: b[3] } : null;
  };
  const openApps = () => sdk.windows.get().map((w) => sdk.appIdOf(w.id));
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(600);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const ARABIC = 'تقرير.txt';
  const NAMES = ['notes.txt', 'todo.md', 'Photos', ARABIC, 'evil.desktop'];

  (async () => {
    await sleep(3000);
    const home = lord.fs.home();
    const desk = `${home}/Desktop`;
    const theme = sdk.deskTheme();
    const rtl = sdk.direction() === 'rtl';
    log(`theme ${theme.id || '-'} ${JSON.stringify(theme.desktopIcons)} ${rtl ? 'rtl' : 'ltr'}`);
    // Lord Workspaces: a new account first names its activity (the set-up covers the work area): skipped
    const S = globalThis.L_shell || {};
    const skip = S['ws.onboard.skip'] && textId(S['ws.onboard.skip']);
    if (skip) { await click(skip, 1500); }

    sdk.setDeskIconsPrefs({ on: true });
    const main = sdk.mainDisplay();
    const area = sdk.workAreaOf(main);
    // a widget at the start corner, where the first icons would go: the icons flow around it
    const W = { x: rtl ? area.x + area.w - 40 - 300 : area.x + 40, y: area.y + 40, w: 300, h: 220 };
    sdk.registerWidgetType('sceneblock', ({ widget }) => React.createElement(sdk.View, { style: { position: 'absolute', left: widget.x, top: widget.y, width: widget.w, height: widget.h, backgroundColor: 'rgba(40,40,48,0.85)', borderRadius: 12 } }));
    sdk.setWidgets('sceneblock', [{ id: 'b', ...W }]);
    await sleep(3500);

    const boxes = NAMES.map(iconBox);
    step('the Desktop folder is drawn', boxes.every(Boolean), NAMES.filter((x, i) => !boxes[i]).join(','));
    step('the Arabic name is drawn', !!textId(ARABIC));
    const got = boxes.filter(Boolean);
    const onWidget = got.filter((b) => meet(b, W)).map((b) => b.name);
    step('no icon overlaps the widget', got.length > 0 && !onWidget.length, onWidget.join(','));
    const pairs = [];
    for (let i = 0; i < got.length; i++) for (let j = i + 1; j < got.length; j++) if (meet(got[i], got[j])) pairs.push(`${got[i].name}~${got[j].name}`);
    step('no two icons overlap', !pairs.length, pairs.join(' '));
    const outside = got.filter((b) => b.x < area.x || b.y < area.y || b.x + b.w > area.x + area.w + 1 || b.y + b.h > area.y + area.h + 1).map((b) => b.name);
    step('every icon is inside the work area', got.length > 0 && !outside.length, `${outside.join(',')} work ${JSON.stringify(area)}`);
    const startX = rtl ? Math.max(...got.map((b) => b.x + b.w)) : Math.min(...got.map((b) => b.x));
    step('the icons start at the start edge', rtl ? area.x + area.w - startX < 420 : startX - area.x < 420, `${startX}`);
    await shot('icons and a widget');

    // F2 renames: the field starts with the name up to its extension selected (sdk/filenames.js renameSelection, as
    // Files), so typing "memo" makes memo.txt
    await click(textId('notes.txt'));
    step('a click selects', sel().join() === 'notes.txt', sel().join());
    key(60, 'F2');
    await sleep(600);
    step('F2 opens the rename field', sdk.hasTextFocus());
    await shot('renaming');
    for (const ch of 'memo') { globalThis.__lordKey(30, 1, ch, ch, ch, 0); await sleep(8); globalThis.__lordKey(30, 0, ch, '', '', 0); await sleep(8); }
    await sleep(200);
    key(28, 'Enter');
    await sleep(1800);
    step('F2 renames on disk', exists(`${desk}/memo.txt`) && !exists(`${desk}/notes.txt`));
    step('the renamed icon is drawn', !!textId('memo.txt'));

    // open: a folder in Files, a note in an app
    const before = openApps();
    await dbl(textId('Photos'));
    const afterFolder = openApps();
    step('a double click opens a folder in Files', afterFolder.filter((a) => a === 'files').length > before.filter((a) => a === 'files').length, afterFolder.join(','));
    await shot('a folder opened');
    await dbl(textId('memo.txt'));
    const afterNote = openApps();
    step('a double click opens a note in an app', afterNote.length > afterFolder.length, afterNote.join(','));
    await shot('a note opened');
    await dbl(textId('evil.desktop'));
    await sleep(1000);
    step('a .desktop in the Desktop folder never runs', !exists(`${home}/RAN`));
    log('done');
  })();
})();
