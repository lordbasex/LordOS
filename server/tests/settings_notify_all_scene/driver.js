// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_notify_all_scene (GitHub #690): Settings →
// Notifications → All apps at once. The sound for every app with the pointer: chosen (heard), said before it is applied
// (nothing is stored yet), Cancel, then Change, and Undo; what is stored is compared with what was there. Run it with
// every official theme, dark and light, es and ar. SCENE_SIZE=1280x1100 shows the section whole. Lines start with
// "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = id ? lord.getLayout(id) : null; return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out.sort((a, b) => box(a)[1] - box(b)[1]); };
  const shown = (label) => textIds(label).length > 0;
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = async (id) => { const b = box(id); if (!b) return false; const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); await sleep(700); return true; };
  const press = (label, which = 0) => { const l = textIds(label); const id = l[which < 0 ? l.length + which : which]; return click(id ? P.parent.get(id) : null); };
  const t = (k, v) => sdk.t(`prefs.notif.${k}`, v);
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const apps = () => JSON.stringify(Object.entries(sdk.settings.get().notifications?.apps || {}).sort());
  (async () => {
    await sleep(3000);
    sdk.settings.set((s) => ({ ...s, notifications: { dnd: false, grouping: 'app', seen: ['mail', 'backup'],
      apps: { mail: { style: 'alert', sound: 'chime' }, clock: { sound: false }, store: { allow: false } } } }));
    const before = apps();
    sdk.wm.open('settings', { args: { section: 'notifications' } });
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'settings');
    if (w) { sdk.wm.resize(w.id, 980, Math.min(1000, lord.screen.height - 90)); sdk.wm.center(w.id); }
    await sleep(1200);
    step('the section, before the apps', shown(t('all.title')) && box(textIds(t('all.title'))[0])[1] < box(textIds(t('apps'))[0])[1]);
    step('three settings say they vary', textIds(t('all.mixed')).length === 3, `${textIds(t('all.mixed')).length}`);
    step('it says what the default sound is', shown(t('all.soundHint')));
    await shot('page');

    // ---- the sound: chosen, said, not stored ----
    await press(t('all.mixed'), 2);
    step('the menu offers the sounds', ['default', 'none', 'pop', 'chime', 'ping', 'drop'].every((c) => shown(t(`tone.${c}`))));
    await press(t('tone.pop'), -1);
    const total = 10;                    // the built-in apps that notify, Mail among them, and the web app that follows LordOS
    const ask = [...P.texts.values()].find((s) => s.startsWith(t('all.ask', { count: 0 }).split('0')[0]) && s.endsWith(t('all.ask', { count: 0 }).split('0')[1])) || '';
    step('it says what will change and in how many apps', shown(`${t('sound')}: ${t('tone.pop')}`) && !!ask, ask);
    step('the web app with its own sound is said apart', shown(t('all.own', { count: 1 })));
    step('it was heard, and nothing is stored yet', P.played.includes('pop') && apps() === before);
    await shot('ask');
    await press(sdk.t('shell.dialog.cancel'));
    step('Cancel: nothing changed', apps() === before && textIds(t('all.mixed')).length === 3);

    // ---- Change, then Undo ----
    await press(t('all.mixed'), 2);
    await press(t('tone.pop'), -1);
    await press(t('all.apply'));
    const a = sdk.settings.get().notifications.apps;
    const count = Object.values(a).filter((x) => x.sound === 'pop').length;
    step('every app has the sound', count === total, `${count}`);
    step('the other settings are the same', a.mail.style === 'alert' && a.store.allow === false && !('style' in a.clock) && !('allow' in a.clock), JSON.stringify([a.mail, a.store, a.clock]));
    step('it says how many changed, with Undo', shown(t('all.done', { count })) && shown(sdk.t('shell.edit.undo')));
    step('a new app starts with the default', JSON.stringify(sdk.appNotifyPrefs('linux:new-app')) === JSON.stringify({ allow: true, style: 'banner', sound: true, lock: true }));
    await shot('changed');
    await press(sdk.t('shell.edit.undo'));
    step('Undo gives back what was there', apps() === before, apps());

    // ---- Deny for all: LordOS's own warnings are said ----
    await press(t('all.mixed'), 0);
    await press(sdk.t('webapps.perm.deny'), -1);
    step('Deny says LordOS\'s own warnings won\'t show either', shown(t('all.offWarn')));
    step('and that the alarms go on', shown(t('alarms')));
    await shot('deny');
    await press(sdk.t('shell.dialog.cancel'));
    await press(t('all.mixed'), 1);
    await press(t('style.none'), -1);
    step('None says it too', shown(t('all.offWarn')) && shown(t('alarms')));
    await shot('none');
    await press(sdk.t('shell.dialog.cancel'));

    // ---- an alarm that rings with everything of Clock's denied: its Stop is there ----
    sdk.wm.close((sdk.windows.get() || []).find((x) => x.app === 'settings')?.id);
    sdk.setAppNotifyPrefs('clock', { allow: false });
    sdk.timerStart(1);
    await sleep(2500);
    step('the timer rings with Clock denied: Stop is on the screen', shown(sdk.t('clock.alarm.stop')));
    await shot('timer');
    await press(sdk.t('clock.alarm.stop'));
    P.played.length = 0;
    await sleep(3500);
    step('Stop stops it', !shown(sdk.t('clock.alarm.stop')) && P.played.length === 0, `${P.played.length}`);
    log('done');
  })().catch((e) => { log(`driver failed missing (${e && e.message})`); log('done'); });
})();
