// cube_community_scene.mjs — the scene of tests/cube_community_test.mjs (not run by itself): the desktop cube with a
// COMMUNITY theme (open to them since 2026-12-06, AGENTS.md "The desktop cube"). The running theme is one installed from
// a file (user: true) whose theme.json lists "cube"; lord.cube is a stub that keeps the engine's contract
// (/var/tmp/lordos-cube/api.md section 2) and its gate (server/src/cube/gate.c, unit-tested in C by cube-gate-test): an
// open is refused unless the person pressed something in the last second, and one press opens once. Through the
// community facade (sdk/themeapi.js makeThemeSdk) it checks that the theme:
//   - gets the cube's names (openCube, closeCube, cubeState, cubeKeys, cubeSupported) but never the person's own
//     (cubePatch) and cannot write the cube's settings (desktopEffect, cube) with settings.set;
//   - switching desktops on its own (switchDesktop from a timer: no press) gets no cube, and the desktop still switches;
//   - after the person's key, switchDesktop goes through the cube: the engine's 'closed'/'select' switches the desktop,
//     an 'esc' leaves it where it was;
//   - openCube with no press is refused; with a press it opens once, and a second openCube on the same press is refused;
//   - a snapshot is asked for the desktop being left (never read back: the stub has no such call, nor does the engine).
// Prints one line per check: "ok <name>" or "FAIL <name> <detail>".

const sdk = await import('@lordos/sdk');
const { makeThemeSdk } = await import('../../sdk/themeapi.js');

const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${name}` : `FAIL ${name} got ${g}, want ${w}`);
};
const flush = async () => { for (let i = 0; i < 10; i++) await new Promise((res) => setImmediate(res)); };

// the community session's host natives (js_theme.c): a call into the theme's code, and whose realm a function is
lord.themeCall = (f, ...a) => f(...a);
lord.themeRealmFn = () => 0;
const { startDesktops } = await import('../../sdk/desktops.js');
startDesktops();

// the running theme: a community one, installed from a file, that lists "cube"
lord.themes = { list: () => [{ id: 'reef', current: true, user: true, meta: JSON.stringify({ name: 'Reef', supports: ['accent', 'cube'] }) }] };

// lord.cube: the engine's contract, with gate.c's rule (one press, one open, within CUBE_ACTIVATION_MS)
const calls = [];
let pressAt = -1, open = false, now = 1000;
const ACTIVATION_MS = 1000;
lord.cube = {
  available: () => ({ ok: true, why: '' }),
  open: (o) => {
    const fresh = pressAt >= 0 && now - pressAt <= ACTIVATION_MS;
    pressAt = -1;                              // spent, also when refused
    const r = open ? 'busy' : !fresh ? 'refused' : '';
    calls.push(['open', o && o.mode, r]);
    if (r === '') { open = true; globalThis.__lordCube('open', { mode: o.mode, face: o.current, faces: o.faces.length }); }
    return r;
  },
  close: () => { const was = open; open = false; calls.push(['close']); return was; },
  state: () => ({ open, mode: 'rotate', face: 0, faces: 2, quality: 'medium', why: '' }),
  snapshot: (id) => { calls.push(['snapshot', id]); return true; },
  forget: (id) => { calls.push(['forget', id]); },
  config: () => { calls.push(['config']); return ''; },
};
const press = () => { pressAt = now; };          // what main.c's evdev path tells gate.c
const engineCloses = (why, id, face) => { open = false; globalThis.__lordCube('closed', { why, id, face }); };

sdk.settings.set({ desktopEffect: 'cube' });
sdk.setDesktopCount(3);
await flush();
const list = sdk.desktopList.get();
check('three desktops', list.length, 3);

const facade = makeThemeSdk({ id: 'reef', caps: [] });
check('the facade has the cube', ['openCube', 'closeCube', 'cubeState', 'cubeKeys', 'cubeSupported', 'cubeAvailable'].map((n) => n in facade), [true, true, true, true, true, true]);
check('the facade has no person-only name', ['cubePatch', 'cubeSwitch', 'cubeLeaving', 'takeCubeSwitched'].map((n) => n in facade), [false, false, false, false]);
check('a community theme that lists cube supports it', facade.cubeSupported(), true);
check('the cube is the switch effect', sdk.cubeOn(), true);

// the theme can't choose the cube's settings for the person
facade.settings.set({ desktopEffect: 'slide', cube: { quality: 'high', glass: 0.1 } });
await flush();
check('settings.set from the theme changes neither desktopEffect nor cube', [sdk.settings.get().desktopEffect, sdk.settings.get().cube?.glass ?? null], ['cube', null]);

// 1. the theme switches by itself (a timer, no press): no cube, the desktop switches anyway
calls.length = 0;
now += 5000;
facade.switchDesktop(list[1]);
await flush();
check('no press: lord.cube.open refused', calls.filter((c) => c[0] === 'open').map((c) => c[2]), ['refused']);
check('no press: the desktop still switched', sdk.activeDesktop.get(), list[1]);
check('no press: the cube never showed', sdk.cubeState.get().open, false);

// 2. the person's key, then the theme's switchDesktop: through the cube; 'select' switches
calls.length = 0;
now += 5000;
press();
now += 120;
facade.switchDesktop(list[2]);
await flush();
check('after a press: the cube opened for the switch', calls.filter((c) => c[0] === 'open').map((c) => [c[1], c[2]]), [['switch', '']]);
// the desktop being left is kept right before the cube opens (the press is fresh, the screen still shows it): after
// the turn the press can be too old and the display shows the cube (cube VM QA, 2026-12-06)
check('the desktop being left is kept right before the cube opens', calls.map((c) => c[0]).filter((c) => c === 'snapshot' || c === 'open').slice(0, 2), ['snapshot', 'open']);
check('that snapshot is of the desktop being left', calls.find((c) => c[0] === 'snapshot')?.[1], `d${list[1]}`);
check('while it turns, the desktop is still the old one', sdk.activeDesktop.get(), list[1]);
engineCloses('select', String(list[2]), 2);
await flush();
check('the engine\'s select switched the desktop', sdk.activeDesktop.get(), list[2]);
check('after the switch the desktop left is asked once more (refused by the engine when the press is too old)', calls.filter((c) => c[0] === 'snapshot').length, 2);

// 3. free rotation: openCube without a press is refused; with one it opens once
calls.length = 0;
now += 5000;
check('openCube with no press: refused', facade.openCube(), false);
press();
now += 50;
calls.length = 0;
check('openCube right after a press: opens', facade.openCube(), true);
check('openCube keeps the desktop it opens from before it opens', calls.map((c) => c[0]).filter((c) => c === 'snapshot' || c === 'open'), ['snapshot', 'open']);
check('cubeState says open', facade.cubeState.get().open, true);
engineCloses('esc', String(list[2]), 2);
await flush();
check('Esc leaves the desktop where it was', sdk.activeDesktop.get(), list[2]);
now += 500;
check('the same press never opens twice', facade.openCube(), false);
press();
now += ACTIVATION_MS + 1;
check('a press older than a second does not open', facade.openCube(), false);
check('the engine saw exactly these opens', calls.filter((c) => c[0] === 'open').map((c) => c[2]), ['', 'refused', 'refused']);

// 4. an agent's input closes it (engine's 'agent'): the desktop stays
press();
now += 10;
facade.openCube();
engineCloses('agent', String(list[0]), 0);
await flush();
check('an agent\'s input closes it and the desktop stays', sdk.activeDesktop.get(), list[2]);

// 5. the theme never calls lord.cube.config (the person's settings reach it only from LordOS's own code)
// 6. (GitHub #690) an alarm of LordOS's Clock is shown while it rings whatever the settings say (sdk/notify.js notifyRinging): never a theme's
// notice, whatever it says it is, nor an alarm a theme would set
sdk.settings.set({ notifications: { dnd: true, apps: {} } });
facade.notify({ app: 'clock', title: 'x', ringing: true, always: true, sticky: true });
check('a theme\'s notice is the theme\'s, and Do Not Disturb hides it', [sdk.notifications.get().length, sdk.notifyHistory.get()[0]?.app], [0, 'theme']);
facade.settings.set({ clock: { alarms: [{ id: 'x', h: 9, m: 0, days: [], label: 'Not yours', on: true }] } });
check('it can\'t set an alarm', [(sdk.settings.get().clock?.alarms || []).length, ...['notifyRinging', 'timerStart', 'clockAlarms'].map((k) => k in facade)], [0, false, false, false]);
check('nothing the theme did reached lord.cube.config from its facade', typeof facade.cubeConfig, 'undefined');
