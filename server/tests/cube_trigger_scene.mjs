// cube_trigger_scene.mjs — the scene of `node tests/workspaces_test.mjs cube_trigger_scene.mjs default`: a style's
// <View cubeTrigger> reaches lord-server as lord.setProp(node, 'cubeTrigger', true) (runtime/index.js), so a press of the
// person's on the shell's pager or cube button can open the cube (server/src/cube/trigger.h). Before, the runtime
// dropped the prop: on the live ISO (cube VM QA, 2026-12-06) a click on the Cube style's pager always fell back to the
// Overview and "Turn the cube" in its menu did nothing; only the keys opened it. Prints "ok …" / "FAIL …".
import React from 'react';
import * as rt from '@lordos/runtime';

const { props } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const marked = () => [...props.entries()].filter(([, p]) => 'cubeTrigger' in p).map(([id, p]) => [id, p.cubeTrigger]);

let on = true;
let set = null;
function Pager() {
  const [, force] = React.useState(0);
  set = () => force((n) => n + 1);
  return h(rt.View, { style: { width: 400, height: 100 } },
    h(rt.View, { cubeTrigger: on, style: { width: 80, height: 24 } }),
    h(rt.View, { style: { width: 80, height: 24 } }));
}
rt.render(h(Pager));
await flush();
let m = marked();
check('the marked node is told to lord-server', m.length === 1 && m[0][1] === true, JSON.stringify(m));
on = false; set(); await flush();
m = marked();
check('unmarked again: told false', m.length === 1 && m[0][1] === false, JSON.stringify(m));
on = 'yes'; set(); await flush();
m = marked();
check('any truthy value is sent as a boolean', m.length === 1 && m[0][1] === true, JSON.stringify(m));
