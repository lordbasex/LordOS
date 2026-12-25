// display_off_scene_stubs.js — lord.display for tests/display_off_scene.mjs, before the SDK loads: three displays, and the
// calls that turn one off or on, as server/src/hw/display.c answers them (its own test is tests/lid_test.c).
import './battery_settings_scene_stubs.js';
import prefsEn from '../../assets/locales/en/prefs.json';

const catalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'prefs' ? JSON.stringify(prefsEn) : catalog(lang, ns));

const res = [{ w: 1920, h: 1080, rates: [60000] }];
const out = (id, connector, x, main) => ({ id, connector, identity: `m${id}`, name: `Monitor ${id}`, builtin: false, connected: true, main, active: true, lidClosed: false, off: false,
  preferred: { w: 1920, h: 1080 }, recommended: 100, resolutions: res, mode: { w: 1920, h: 1080, refresh: 60000 }, rotation: 0, autoRotation: 0, scale: 100, x, y: 0, w: 1920, h: 1080, pw: 1920, ph: 1080 });
export const card = { outs: [out(1, 'DP-1', 0, true), out(2, 'HDMI-A-1', 1920, false), out(3, 'DP-2', 3840, false)], calls: [], saved: 0 };
const list = () => ({ onMonitor: true, mirror: false, outputs: card.outs.map((o) => ({ ...o })), backlight: [], keyboardLight: [] });
export const tell = () => globalThis.__lordHw('display', list());
lord.display = new Proxy({
  list,
  apply: (id, w, h, hz, rot, scale, off) => {
    card.calls.push(off === undefined ? ['mode', id, w, h] : [off ? 'off' : 'on', id]);
    const o = card.outs.find((x) => x.id === id);
    if (off === undefined) { o.mode = { w, h, refresh: hz }; return true; }
    if (off && card.outs.filter((x) => x.active).length < 2) return false;
    o.off = off; o.active = !off;
    return true;
  },
  save: () => { card.saved++; return true; },
  temperature: () => 6500, loginScale: () => null,
}, { get: (o, k) => (k in o ? o[k] : () => undefined) });
lord.wayland = new Proxy({ info: () => ({}) }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
lord.themes = new Proxy({ list: () => [], current: () => 'default' }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
