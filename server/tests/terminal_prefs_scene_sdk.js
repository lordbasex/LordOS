// terminal_prefs_scene_sdk.js — '@lordos/sdk' for tests/terminal_prefs_scene.mjs: the whole SDK over
// textfield_menu_test.mjs's stub lord, with no terminal sessions, a home folder and a window-sized layout.
import './battery_settings_scene_stubs.js';
globalThis.lord.term = new Proxy({ list: () => [], info: () => null }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
globalThis.lord.getLayout = () => [0, 0, 1100, 760];
const fsBase = globalThis.lord.fs;
globalThis.lord.fs = new Proxy({ home: () => '/home/test', list: () => [], volumes: () => [], stat: () => null },
  { get: (o, k) => (k in o ? o[k] : (fsBase && fsBase[k]) || (() => undefined)) });
export * from '../../sdk/index.js';
