// driver.js — goes after the theme bundle in tests/app_scene_headless.sh inputsource_bar_scene (0.8.10.3): the input source
// and the network item in the bar (#529, #476). Run it with default (Flow) and classic, dark and light.
// Checks: with one input source the grab name has no "+kbd" (⌃⌥Space stays a Linux app's); with two it ends in "+kbd"
// (lord-server keeps ⌃⌥Space and ❖⌥Space from the app in front, server/src/wl/keygrab.c) and the indicator shows US;
// ⌃⌥Space goes to the next source (あ); back to one source the "+kbd" goes. Classic: the indicator on a taskbar at the
// left too. The network item: Privacy's switch (netItemPatch) with Desktop & Dock's Network off turns both on and the item
// shows stacked; side by side it is one line. Screenshots: the indicator, after ⌃⌥Space, Classic at the left, the item
// stacked and side by side.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const shownText = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const shownMatch = (re) => { for (const [raw, t] of P.texts) if (re.test(t)) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const lastGrab = () => P.grabs[P.grabs.length - 1] || '';
  const key = (code, down, flags) => globalThis.__lordKey(code, down ? 1 : 0, '', '', down && code === 57 ? ' ' : '', flags);
  let n = 0;
  const shot = async (name, wait = 600) => {
    n++;
    await sleep(wait);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  (async () => {
    await sleep(3000);
    sdk.settings.set({ keyboards: [{ layout: 'us', variant: '' }], keyboardIndex: 0 });
    await sleep(600);
    step('one source: no +kbd grab', !lastGrab().endsWith('+kbd'), lastGrab());
    sdk.settings.set({ keyboards: [{ layout: 'us', variant: '' }, { layout: 'us', variant: '', ime: 'kana' }], keyboardIndex: 0 });
    await sleep(800);
    step('two sources: +kbd grab', lastGrab().endsWith('+kbd'), lastGrab());
    step('indicator shows US', !!shownText('US'));
    await shot('indicator US');
    // ⌃⌥Space: Ctrl (29) and Alt (56) held, then Space (57)
    key(29, true, 2); key(56, true, 6); key(57, true, 6); key(57, false, 6); key(56, false, 2); key(29, false, 0);
    await sleep(800);
    step('Ctrl+Alt+Space: next source', (sdk.settings.get().keyboardIndex || 0) === 1, String(sdk.settings.get().keyboardIndex));
    step('indicator shows あ', !!shownText('あ'));
    await shot('indicator kana');
    // Classic's taskbar is at the bottom (the indicator low on the screen); Flow's bar is at the top
    const at = box(shownText('あ') || 0);
    const classic = !!at && at[1] > 200;
    if (classic) {
      sdk.settings.set({ taskbarPosition: 'left' });
      await sleep(1200);
      const left = box(shownText('あ') || 0);
      step('classic left taskbar: indicator shows', !!left && left[0] < 80, left ? left.map(Math.round).join(',') : 'none');
      await shot('classic left');
      sdk.settings.set({ taskbarPosition: 'bottom' });
      await sleep(800);
    }
    sdk.settings.set({ keyboards: [{ layout: 'us', variant: '' }], keyboardIndex: 0 });
    await sleep(600);
    step('back to one source: +kbd gone', !lastGrab().endsWith('+kbd'), lastGrab());
    // (#476) Privacy's switch with Desktop & Dock's Network off
    sdk.settings.set(sdk.menuBarPatch(sdk.settings.get(), 'network', false));
    await sleep(300);
    sdk.settings.set(sdk.netItemPatch(sdk.settings.get(), true));
    await sleep(2600);
    const s = sdk.settings.get();
    step('privacy switch turns Network on too', s.monitor?.menuItem === true && s.menuBar?.network === true);
    step('item stacked', !!shownMatch(/^↑[0-9.]+[KMG]?$/) && !!shownMatch(/^↓[0-9.]+[KMG]?$/));
    await shot('net stacked');
    sdk.settings.set({ monitor: { ...sdk.settings.get().monitor, menuSideBySide: true } });
    await sleep(1200);
    step('item side by side', !!shownMatch(/^↑[0-9.]+[KMG]? ↓[0-9.]+[KMG]?$/));
    await shot('net side by side');
    log('done');
  })();
})();
