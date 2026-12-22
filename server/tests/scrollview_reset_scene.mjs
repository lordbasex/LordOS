// scrollview_reset_scene.mjs — the scene of tests/scrollview_reset_test.mjs (not run by itself): the SDK's
// ScrollView rendered through runtime/index.js with a stub `lord` (the banner of the bundle). A view
// 100 px high over 1000 px of content is scrolled to 600, then its resetKey changes. Prints one line
// per check: "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { ScrollView } from '../../sdk/components.jsx';

const { styles } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };

// the scrolled box is the one with a translateY style
const shift = () => {
  for (const s of styles.values()) if ('translateY' in s) return -s.translateY || 0;
  return null;
};
const check = (name, got, want) => console.log(got === want ? `ok ${name}` : `FAIL ${name} got ${got}, want ${want}`);

let setKey = null, setTo = null, tick = null;
const sleep = (ms) => new Promise((res) => setTimeout(res, ms));
const ref = { current: null };
const seen = [];
function Scene() {
  const [key, set] = React.useState('a');
  const [to, setT] = React.useState(undefined);
  const [, setTick] = React.useState(0);
  setKey = set; setTo = setT; tick = () => setTick((n) => n + 1);
  return h(rt.View, { style: { width: 300, height: 100 } },
    h(ScrollView, { scrollRef: ref, resetKey: key, resetTo: to, onScroll: (y, view, wanted) => seen.push(wanted) }, h(rt.View, { style: { height: 1000 } })));
}

rt.render(h(Scene));
await flush();
check('starts at the top', shift(), 0);
ref.current.scrollTo(600);
await flush();
check('scrollTo moves it', shift(), 600);
setKey('a');
await flush();
check('same resetKey keeps the position', shift(), 600);
setKey('b');
await flush();
check('a new resetKey goes back to the top', shift(), 0);
check('offset() agrees', ref.current.offset(), 0);
ref.current.scrollTo(300);
await flush();
check('it scrolls again after a reset', shift(), 300);
setKey('a');
await flush();
check('back to an earlier key also starts at the top', shift(), 0);

// 0.8.10.3 (GitHub #407): resetTo, where a new key opens (Files: each tab's own spot)
setTo(450); setKey('c');
await flush();
check('resetTo opens a new key at that spot', shift(), 450);
check('onScroll says where it was asked to be', seen[seen.length - 1], 450);
ref.current.scrollTo(700);
await flush();
check('it scrolls on from there', shift(), 700);
setTo(450);
await flush();
check('a new resetTo alone (same key) moves nothing', shift(), 700);
setTo(5000); setKey('d');
await flush();
check('resetTo past the end stops at the end', shift(), 900);
check('and onScroll keeps the wanted spot', seen[seen.length - 1], 5000);
setTo(-20); setKey('e');
await flush();
check('a negative resetTo is the top', shift(), 0);
setTo(undefined); setKey('f');
await flush();
check('no resetTo: the top, as before', shift(), 0);
// a folder still being listed: the content is short at first, then grows; the view goes on to the kept spot
globalThis.__contentH = 150;
setTo(600); setKey('g');
await flush(); await sleep(80); tick(); await flush(); await sleep(80); await flush();
check('short content: stops at its end', shift(), 50);
check('onScroll still wants the kept spot', seen[seen.length - 1], 600);
globalThis.__contentH = 1000;
tick(); await flush(); await sleep(80); await flush();
check('the content grows: on to the kept spot', shift(), 600);
// 0.8.10.3 (QA R9): the content gets shorter by itself, so nothing redraws the view: it goes to the new end by itself
// instead of staying past it, blank (Settings → Android after Remove Android)
let setPart = null;
function Part() { const [n, set] = React.useState(0); setPart = set; return h(rt.View, { style: { height: 10 + n } }); }
rt.render(h(rt.View, { style: { width: 300, height: 100 } }, h(ScrollView, { scrollRef: ref, key: 'own' }, h(Part))));
await flush(); await sleep(80); await flush();
ref.current.scrollTo(600);
await flush();
check('scrolled down', shift(), 600);
globalThis.__contentH = 150;
setPart(1);
await flush(); await sleep(150); await flush();
check('shorter content: the view stops at its end', shift(), 50);
globalThis.__contentH = 60;
setPart(2);
await flush(); await sleep(150); await flush();
check('content that fits: the top', shift(), 0);
process.exit(0);
