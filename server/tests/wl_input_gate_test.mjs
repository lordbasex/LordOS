// wl_input_gate_test.mjs — everything that goes to a client as input passes one gate (src/wl/wl.c wl__input, the rule is
// droid/droidagent.h): to an Android window an AI agent's input may not go while Android has the camera or the microphone.
// This reads src/wl/*.c, lists every event sent there, and fails for one that is neither known as not being input
// (NOT_INPUT, SAID: a reason each) nor sent after a call of wl__input in the same function. A new sender, or a new
// protocol, has to be put in one of the two.
import { readFileSync, readdirSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const DIR = join(dirname(fileURLToPath(import.meta.url)), '../src/wl');

// Events that tell a client about itself, the screen or what it asked for; nothing in an app is pressed with them.
const NOT_INPUT = [
  /^(ext_background_effect|wp_drm_lease|wp_presentation|wp_fractional_scale|wp_image_description|wp_color_|zxdg_(ex|im)ported|zxdg_output|zxdg_toplevel_decoration|zwp_linux_|xdg_toplevel_icon|xdg_(toplevel_)?session)/,
  /^wl_(output|buffer|callback|surface)_send_/,
  /^wl_seat_send_(name|capabilities)$/,
  /^wl_keyboard_send_(keymap|repeat_info)$/,
  /^xdg_activation_token_v1_send_done$/,             // the answer to the token it asked for
  /^xdg_wm_base_send_ping$/,
  /^xdg_toplevel_send_(wm_capabilities|configure_bounds)$/,
  /^xdg_surface_send_configure$/,                    // closes a configure sent (and gated) before it
  /^xdg_popup_send_/,                                // its own menu's place, or its end
  /^wl_data_source_send_|^zwp_primary_selection_source_v1_send_/,   // to the app the data comes from
  /^wl_data_offer_send_(action|source_actions)$/,    // an offer it already has
  /^zwp_keyboard_shortcuts_inhibitor|^zwp_(locked|confined)_pointer/,
  /^ext_idle_notification/,
  /^zwp_tablet_(seat_v2|v2)_send_|^zwp_tablet_tool_v2_send_(type|hardware_\w+|capability|done|removed)$/,
  /^zwp_tablet_pad_v2_send_(group|path|buttons|done|removed)$|^zwp_tablet_pad_group_v2_send_(buttons|ring|strip|dial|done)$/,
];
// An event that is input elsewhere, in a function where it isn't, or where the caller passed the gate.
const SAID = {
  'wl_pointer_send_enter seat_get_pointer': 'a pointer just asked for: where it is',
  'wl_pointer_send_frame seat_get_pointer': 'the same',
  'wl_pointer_send_leave pointer_enter': 'an end', 'wl_pointer_send_frame pointer_enter': 'closes its leave, and the enter that was gated',
  'wl_keyboard_send_leave wl_set_focus': 'an end',
  'wl_data_device_send_leave dnd_leave': 'an end',
  'wl_keyboard_send_modifiers wl_send_shortcut': 'never to an Android window: it returns before',
  'wl_keyboard_send_key wl_send_shortcut': 'the same',
  'wl_pointer_send_frame pointer_frames': 'closes what wl_input_swipe, pinch and hold sent',
  'zwp_pointer_gesture_swipe_v1_send_begin wl_input_swipe': 'gated in gesture_target', 'zwp_pointer_gesture_swipe_v1_send_update wl_input_swipe': 'the same',
  'zwp_pointer_gesture_swipe_v1_send_end wl_input_swipe': 'the same',
  'zwp_pointer_gesture_pinch_v1_send_begin wl_input_pinch': 'the same', 'zwp_pointer_gesture_pinch_v1_send_update wl_input_pinch': 'the same',
  'zwp_pointer_gesture_pinch_v1_send_end wl_input_pinch': 'the same',
  'zwp_pointer_gesture_hold_v1_send_begin wl_input_hold': 'the same', 'zwp_pointer_gesture_hold_v1_send_end wl_input_hold': 'the same',
  'wl_pointer_send_axis_source wl_input_wheel': 'gated in wl_pointer, its caller', 'wl_pointer_send_axis_value120 wl_input_wheel': 'the same',
  'wl_pointer_send_axis_discrete wl_input_wheel': 'the same', 'wl_pointer_send_axis wl_input_wheel': 'the same',
  'wl_touch_send_orientation wl_input_touch_orientation': 'a touch that went down through the gate', 'wl_touch_send_frame wl_input_touch_frame': 'the same',
  'zwp_text_input_v3_send_done ti_commit': 'the answer to its commit',
  'zwp_text_input_v3_send_enter mgr_get': 'its field exists: the keyboard is there already', 'zwp_text_input_v3_send_enter wl_textinput_focus': 'follows the keyboard (send_enter_keyboard)',
  'zwp_text_input_v3_send_leave wl_textinput_focus': 'an end',
  'wl_resource_post_event bind_kde_deco': 'decorations', 'wl_resource_post_event kde_create': 'decorations', 'wl_resource_post_event kde_request_mode': 'decorations',
  'zwp_tablet_pad_v2_send_enter pad_enter': 'follows the keyboard', 'zwp_tablet_pad_group_v2_send_mode_switch pad_enter': 'the same', 'zwp_tablet_pad_v2_send_leave pad_leave': 'an end',
};
for (const e of ['motion', 'pressure', 'distance', 'tilt', 'rotation', 'slider']) SAID[`zwp_tablet_tool_v2_send_${e} send_axes`] = 'called by wl_tablet_tool and tool_focus';
for (const e of ['proximity_in', 'down', 'button', 'frame']) SAID[`zwp_tablet_tool_v2_send_${e} tool_focus`] = 'gated in wl_tablet_tool, its caller';
for (const e of ['up', 'button', 'proximity_out', 'frame']) SAID[`zwp_tablet_tool_v2_send_${e} tool_unfocus`] = 'an end';

const EVENT = /\b((?:wl|xdg|zwp|wp|zxdg|zwlr|ext|xx|kde|org_kde)_\w*?_send_\w+|wl_resource_(?:post|queue)_event\w*)\s*\(/g;
const strip = (s) => s.replace(/\/\*[\s\S]*?\*\//g, (c) => c.replace(/[^\n]/g, ' ')).replace(/"(?:\\.|[^"\\\n])*"/g, '""').replace(/\/\/.*/g, '');

/** the functions of a C file as LordOS writes them: the name on a line that starts at column 0, the end at a "}" there */
function functions(src) {
  const out = [];
  let cur = null;
  for (const l of strip(src).split('\n')) {
    if (!cur) {
      const m = /^(?!typedef|struct \w+ \{|#)[A-Za-z_][\w \t*]*?\b(\w+)\s*\(/.exec(l);
      if (m && !/;\s*$/.test(l)) cur = { name: m[1], body: '' };
      else if (EVENT.test(l)) out.push({ name: '(outside any function)', body: l });
      EVENT.lastIndex = 0;
    }
    if (cur) {
      cur.body += `${l}\n`;
      if (/^\}/.test(l) || (/\}\s*$/.test(l) && /^[A-Za-z_]/.test(l))) { out.push(cur); cur = null; }
    }
  }
  if (cur) out.push(cur);
  return out;
}

/** what is wrong in a file, and the names of SAID it used */
function check(file, src, used = new Set()) {
  const bad = [];
  let seen = 0, gated = 0;
  for (const f of functions(src)) {
    for (const m of f.body.matchAll(EVENT)) {
      seen++;
      if (NOT_INPUT.some((r) => r.test(m[1]))) continue;
      const key = `${m[1]} ${f.name}`;
      if (SAID[key]) { used.add(key); continue; }
      const gate = f.body.search(/\bwl__input\s*\(/);
      if (gate < 0 || gate > m.index) bad.push(`${file}: ${f.name} sends ${m[1]} without wl__input before it`);
      else gated++;
    }
  }
  return { bad, seen, gated };
}

let fails = 0;
const ok = (c, what) => { if (!c) { fails++; console.log(`FAIL ${what}`); } };

// the check itself
ok(check('t', 'void f(void) {\n    wl_keyboard_send_key(kb, 1, 2, 3, 4);\n}\n').bad.length === 1, 'an ungated key is found');
ok(check('t', 'void f(void) {\n    wl_keyboard_send_key(kb, 1, 2, 3, 4);\n    if (!wl__input(c, 0)) return;\n}\n').bad.length === 1, 'a gate after it is none');
ok(check('t', 'void f(void) {\n    /* wl__input(c, 0) */\n    wl_touch_send_down(kb, 1);\n}\n').bad.length === 1, 'nor one in a comment');
ok(check('t', 'void f(void) {\n    if (!wl__input(c, 0)) return;\n    wl_keyboard_send_key(kb, 1);\n}\n').bad.length === 0, 'a gated one passes');
ok(check('t', 'void f(void) { xx_new_v1_send_poke(r); }\n').bad.length === 1, 'a protocol nobody classified is found');

const used = new Set();
let seen = 0, gated = 0;
for (const f of readdirSync(DIR).filter((n) => /\.[ch]$/.test(n)).sort()) {
  const src = readFileSync(join(DIR, f), 'utf8'), r = check(f, src, used);
  for (const b of r.bad) ok(false, b);
  seen += r.seen; gated += r.gated;
  const raw = (strip(src).match(EVENT) || []).length;
  ok(raw === r.seen, `${f}: ${raw} events in the file, ${r.seen} found inside its functions`);
  // the rule is asked in one place
  ok(f === 'wl.c' || !/\bdroidagent_gate\s*\(/.test(strip(src)), `${f}: asks the rule itself; wl__input does`);
}
ok(gated >= 30, `only ${gated} gated events: the reader of C lost them`);
for (const k of Object.keys(SAID)) ok(used.has(k), `SAID "${k}" isn't in the code now`);
// what JavaScript sends is as its run is, in the one wrapper of its native calls
const js = strip(readFileSync(join(DIR, '../ui/js.c'), 'utf8')), wrap = functions(js).find((f) => f.name === 'prof_call');
ok(wrap && /droidagent_late\(js_run_origin\(\) >= HANDS_ORIGIN_AGENT\);\s*JSValue r = JS_Call\(c, data\[0\][^;]*;\s*droidagent_back\(was\);/.test(wrap.body), 'js.c prof_call carries the run\'s origin');
console.log(`wl_input_gate_test: ${seen} events sent, ${gated} of them input through the gate, ${fails} failed`);
process.exit(fails ? 1 : 0);
