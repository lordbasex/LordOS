// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_flatpak_folders_scene (0.8.9.6.3): the
// folders a Flatpak app may change (docs/FLATPAK.md, "Folders an app may change"). Files' "Open with" of a document in
// a folder that is read-only in the app's view asks the first time (the sheet; "Only this file" is remembered, "Allow
// the folder" adds it and opens the file in place); Files' "Let a Flatpak app save here…" picks the app and confirms;
// Settings → Flatpak lists the apps and each app's page its folders (one gone: unavailable) and its "Only this file"
// answers. Screenshots of each; run it in Spanish and Arabic too. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textId = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const shownTexts = () => { const out = []; for (const [raw, s] of P.texts) { const id = P.parent.get(raw); if (id && box(id)) out.push(s); } return out; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  const t = (k, v) => sdk.t(`flathub.folders.${k}`, v);
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(900);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const LO = 'org.libreoffice.LibreOffice';
  (async () => {
    await sleep(2500);
    const home = lord.fs.home();
    const qa = `${home}/a-validar/qa-flatpak`, inf = `${home}/Informes`;
    sdk.wm.open('files', { new: true, args: { path: qa, view: 'icons', nonce: Date.now() } });
    await sleep(2500);
    const fw = (sdk.windows.get() || []).find((x) => x.app === 'files');
    if (fw) { sdk.wm.resize(fw.id, 980, 640); sdk.wm.center(fw.id); }
    await sleep(1200);
    step('the document is in a folder the app can\'t change', lord.flatpak.openFolder(LO, `${qa}/informe.odt`).kind === 'ask');
    step('a folder already allowed opens as is', lord.flatpak.openFolder(LO, `${home}/Proyectos/web`).kind === 'none');

    // 1. "Open with": the sheet
    const done1 = sdk.openWithFlatpak({ id: LO, name: 'LibreOffice' }, `${qa}/informe.odt`);
    await sleep(1200);
    const s1 = shownTexts();
    step('the sheet asks', s1.includes(t('askTitle', { app: 'LibreOffice', folder: 'qa-flatpak' })) && s1.includes(t('onlyFile')) && s1.includes(t('allowFolder')));
    await shot('open with: the question');
    const allowBtn = textId(t('allowFolder'));
    if (allowBtn) click(allowBtn);
    await done1;
    await sleep(800);
    step('Allow the folder: listed', lord.flatpak.openFolder(LO, `${qa}/informe.odt`).kind === 'none');
    step('then opened in place', P.launched.some((l) => l.id === LO && l.path === `${qa}/informe.odt`));

    // "Only this file": remembered, not asked again
    const done2 = sdk.openWithFlatpak({ id: LO, name: 'LibreOffice' }, `${inf}/trimestre.odt`);
    await sleep(1000);
    const onlyBtn = textId(t('onlyFile'));
    step('asked for another folder', !!onlyBtn);
    if (onlyBtn) click(onlyBtn);
    await done2;
    await sleep(500);
    step('Only this file: remembered', lord.flatpak.openFolder(LO, `${inf}/trimestre.odt`).kind === 'only');
    const before = P.launched.length;
    await sdk.openWithFlatpak({ id: LO, name: 'LibreOffice' }, `${inf}/trimestre.odt`);
    await sleep(500);
    step('not asked again (opened at once)', P.launched.length === before + 1 && !textId(t('onlyFile')));

    // 2. Files' menu: pick the app, confirm
    const list = [{ id: LO, name: 'LibreOffice' }, { id: 'org.gnome.TextEditor', name: 'Text Editor' }];
    const g = sdk.grantFolder(inf, list);
    await sleep(1000);
    step('the app is picked', shownTexts().includes(t('pickTitle', { folder: 'Informes' })));
    await shot('Files: which app');
    const te = textId('Text Editor');
    if (te) click(te);
    await sleep(1000);
    step('and confirmed', shownTexts().includes(t('confirmDetail', { app: 'Text Editor', folder: '~/Informes' })));
    await shot('Files: confirm');
    const ok = textId(t('allowFolder'));
    if (ok) click(ok);
    await g;
    await sleep(500);
    step('Text Editor may change ~/Informes', lord.flatpak.openFolder('org.gnome.TextEditor', `${inf}/trimestre.odt`).kind === 'none');
    // what is never given
    step('the home, a hidden folder and a link are refused', lord.flatpak.folderOk(home) === 'root' && lord.flatpak.folderOk(`${home}/.config`) === 'hidden' &&
      lord.flatpak.allowFolder(LO, `${home}/.var/app`) === 'hidden' && lord.flatpak.allowFolder('org.not.Installed', qa) === 'app');
    if (fw) sdk.wm.close(fw.id);
    await sleep(800);

    // 3. Settings → Flatpak
    sdk.wm.open('settings', { args: { section: 'flatpak' } });
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'settings');
    if (w) { sdk.wm.resize(w.id, 1000, 760); sdk.wm.center(w.id); }
    await sleep(1500);
    const s3 = shownTexts();
    step('the apps', s3.includes(t('appsTitle')) && s3.includes('LibreOffice') && s3.includes('Text Editor'));
    {
      const any = textId(t('appsTitle'));
      if (any) { const b = box(any); for (let i = 0; i < 20; i++) { ev('wheel', any, b[0] + 5, b[1] + 5, 3); await sleep(30); } }
    }
    await shot('Settings: the apps');
    const row = textId('LibreOffice');
    if (row) click(row);
    await sleep(1500);
    const s4 = shownTexts();
    step('the app\'s page lists its folders', s4.includes(t('listTitle')) && s4.includes('~/a-validar/qa-flatpak') && s4.includes('~/Proyectos/web'));
    step('a folder that is gone: unavailable', s4.includes('~/Viejo') && s4.includes(t('unavailable')));
    step('the Only this file answers', s4.includes(t('onlyTitle')) && s4.includes('~/Informes') && s4.includes('~/Descargas-viejas'));
    await shot('Settings: LibreOffice');
    // Remove, confirmed
    const rm = textId('~/Viejo');
    if (rm) {
      const rows = [];
      for (const [raw, s] of P.texts) if (s === t('remove')) { const id = P.parent.get(raw); if (id && box(id)) rows.push(id); }
      const yv = box(rm)[1];
      const btn = rows.sort((a, b) => Math.abs(box(a)[1] - yv) - Math.abs(box(b)[1] - yv))[0];
      if (btn) click(btn);
      await sleep(1000);
      step('Remove asks', shownTexts().includes(t('removeTitle', { app: 'LibreOffice', folder: 'Viejo' })));
      await shot('Settings: remove');
      // the dialog's own button: the newest "Remove" text
      let last = null, newest = -1;
      for (const [raw, s] of P.texts) if (s === t('remove') && raw > newest) { const id = P.parent.get(raw); if (id && box(id)) { last = id; newest = raw; } }
      if (last) click(last);
      await sleep(1000);
      step('removed', !shownTexts().includes('~/Viejo'));
    }
    const file = sdk.fs.read('.config/lordos/flatpak-folders.json');
    step('the list on disk', file.includes(qa) && file.includes(inf) && !file.includes('/Viejo'), file.length + ' bytes');
    let wrote = false;
    try { sdk.fs.write('.config/lordos/flatpak-folders.json', '{}'); wrote = true; } catch (e) { wrote = false; }
    step('lord.fs can\'t write it', !wrote);
    log('done');
  })();
})();
