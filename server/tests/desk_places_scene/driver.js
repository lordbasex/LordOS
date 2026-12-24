// driver.js — tests/app_scene_headless.sh desk_places_scene (GitHub #410): Home, the Trash, disks and a network place on
// the desktop over made-up disks (pre.js), each with its own picture and a mark only where a system is known; the Trash
// full and empty; internal and external disks switched apart; the Trash opens Files, and Empty Trash asks first.
// Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const S = globalThis.L_shell || {};
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const textId = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const icon = (label) => { const t = textId(label); return t ? P.parent.get(P.parent.get(t)) : null; };
  const under = (id, top) => { for (let i = id; i; i = P.parent.get(i)) if (i === top) return true; return false; };
  const pics = (label) => { const top = icon(label); return top ? [...P.images].filter(([id]) => under(id, top)).map(([, s]) => s.replace(/^.*\//, '').replace(/\.(svg|png)$/, '')).sort().join('+') : 'no icon'; };
  const press = async (id, b = 0, twice) => {
    const l = id && box(id);
    if (!l) return;
    const x = l[0] + l[2] / 2, y = l[1] + l[3] / 2, ev = (t) => globalThis.__lordEvent(t, id, x, y, b);
    ev('move'); ev('down'); ev('up');
    if (twice) { ev('down'); ev('up'); }
    await sleep(1200);
  };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(900);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const named = (name, system) => sdk.t('shell.deskIcons.diskSystem', { name, system });

  (async () => {
    await sleep(3000);
    const skip = S['ws.onboard.skip'] && textId(S['ws.onboard.skip']);
    if (skip) await press(skip);
    sdk.setDeskIconsPrefs({ on: true, size: 'l', places: { home: true, trash: true, drives: true, internal: true, network: true } });
    await sleep(3000);
    const HOME = S['deskIcons.place.home'], TRASH = S['deskIcons.place.trash'];
    const want = [[HOME, 'home'], [TRASH, 'trash-empty'], [named('Main', 'Windows'), 'disk-internal+system-windows'], ['Games', 'disk-internal'],
      [named('root', 'Debian'), 'disk-internal+system-linux'], [named('Studio', 'macOS'), 'disk-external+system-other'], ['Stick', 'disk-stick'],
      ['LordOS', 'disk-stick+system-lordos'], ['Camera', 'disk-card'], ['Film', 'disk-optical'], ['share', 'disk-network']];
    for (const [label, pic] of want) step(`${pic} is drawn`, pics(label) === pic, pics(label));
    await shot('every place');

    await lord.fs.trash(`${lord.fs.home()}/Desktop/notes.txt`);
    sdk.refreshTrash();
    await sleep(2500);
    step('the Trash with something in it', pics(TRASH) === 'trash-full', pics(TRASH));
    await press(icon(TRASH), 2);
    const empty = textId(S['trash.empty']);
    step('its menu has Empty Trash', !!empty);
    await press(empty);
    step('Empty Trash asks first', !!textId(S['trash.confirmTitle']) && lord.fs.trashFull?.() !== false);
    await shot('Empty Trash asks');
    await press(textId(S['trash.cancel']));
    await press(icon(TRASH), 0, true);
    await sleep(1200);
    step('the Trash opens Files', sdk.windows.get().some((w) => sdk.appIdOf(w.id) === 'files'));
    for (const w of sdk.windows.get()) sdk.wm.close(w.id);
    await sleep(800);
    sdk.emptyTrash();
    await sleep(1500);
    step('empty again', pics(TRASH) === 'trash-empty', pics(TRASH));

    sdk.setDeskIconsPrefs({ places: { drives: true, internal: false } });
    await sleep(900);
    step('internal disks off', !icon('Games') && !!icon('Stick') && !!icon('Film'));
    sdk.setDeskIconsPrefs({ places: { drives: false, internal: true, home: false } });
    await sleep(900);
    step('external disks off', !!icon('Games') && !icon('Stick') && !icon('Film') && !icon(HOME));
    sdk.wm.open('settings', { args: { section: 'dock', nonce: 1 } });
    await sleep(3000);
    // down to "Show on the Desktop"
    const T = sdk.t, row = T('settings.deskIcons.place.internal');
    const any = [...P.texts].find(([, s]) => s === T('settings.deskIcons.title'));
    const at = any && lord.getLayout(P.parent.get(any[0]));
    if (at) for (let i = 0; i < 14; i++) { globalThis.__lordEvent('wheel', P.parent.get(any[0]), at[0] + 5, 500, -1); await sleep(60); }
    step('Settings has a row for each kind of disk', [...P.texts.values()].includes(row) && [...P.texts.values()].includes(T('settings.deskIcons.place.drives')));
    await shot('Settings');
    log('done');
  })();
})();
