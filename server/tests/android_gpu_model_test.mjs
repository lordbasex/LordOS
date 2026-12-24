// android_gpu_model_test.mjs — which card Android starts on, how its start is judged and what is remembered
// (sdk/androidgpumodel.js, docs/ANDROID-GPU.md). Pure: node tests/android_gpu_model_test.mjs, from server/.
import * as G from '../../sdk/androidgpumodel.js';
import { startArgOf, startRetryArg, launchWait, launchWaitStart } from '../../sdk/androidsysmodel.js';

let n = 0, bad = 0;
const eq = (name, a, b) => { n++; if (JSON.stringify(a) !== JSON.stringify(b)) { bad++; console.log(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); } };
const offer = { render: 'renderD129', card: 'amdgpu:1002:67df', name: 'AMD Radeon RX 580 Series', why: '' };
const imageId = '2299658240-1797989820-349642752-1797989820';
const mark = { card: offer.card, image: imageId };
const plan = (o) => G.gpuPlan({ offer, imageId, ...o });
const cpu = (why) => ({ render: '', card: '', image: '', why });

// the card by default, the processor by choice
eq('default: the card', plan({}), { render: 'renderD129', ...mark, why: '' });
eq('an unknown choice is the default', plan({ choice: 'fast' }).render, 'renderD129');
eq('the processor chosen', plan({ choice: 'cpu' }), cpu('choice'));
// not offered: each reason, and an older lord-server that says nothing
for (const why of ['gpu', 'software', 'node', 'driver']) eq(`not offered: ${why}`, plan({ offer: { render: '', card: '', name: '', why } }), cpu(why));
eq('no offer at all', plan({ offer: undefined }), cpu('gpu'));
eq('an unknown reason', plan({ offer: { why: '<b>' } }), cpu('gpu'));
for (const render of ['card0', 'renderD12', 'renderD127', 'renderD256', 'renderD0129', 'renderD129 mic=on', '/dev/dri/renderD129', null, 129])
  eq(`a node of another shape: ${render}`, plan({ offer: { ...offer, render } }).render, '');
eq('no images', plan({ imageId: '' }), cpu('gpu'));
eq('every driver droid_gpu.c offers', ['amdgpu:1002:67df', 'i915:8086:3e98', 'xe:8086:64a0', 'virtio_gpu:1af4:10', 'virtio-pci:1af4:1050'].map((card) => plan({ offer: { ...offer, card } }).why), ['', '', '', '', '']);
// a card that failed: for that card and those images only
eq('failed: the processor', plan({ failed: mark }), { render: '', ...mark, why: 'failed' });
eq('failed on another card', plan({ failed: { ...mark, card: 'i915:8086:3e98' } }).render, 'renderD129');
eq('failed with other images', plan({ failed: { ...mark, image: '1-2-3-4' } }).render, 'renderD129');
eq('the node\'s number may change: still that card', plan({ offer: { ...offer, render: 'renderD128' }, failed: mark }).why, 'failed');
eq('a broken mark is no mark', plan({ failed: { card: 'x', image: imageId } }).render, 'renderD129');
// starts that never got an answer
let t = G.gpuTryNext(null, mark);
eq('the first try', t, { ...mark, n: 1 });
eq('one unanswered start: tried again', plan({ tried: t }).render, 'renderD129');
t = G.gpuTryNext(t, mark);
eq('two unanswered starts: the processor', [t.n, plan({ tried: t }).why], [2, 'failed']);
eq('another image counts from one', G.gpuTryNext(t, { ...mark, image: '1-2-3-4' }).n, 1);

// the watch
const run = (steps, render = 'renderD129') => { let w = G.gpuWatchStart(0, render), r = null; for (const [now, st] of steps) { r = G.gpuWatch(w, st, now); w = r.w; if (r.verdict !== 'wait') return [now, r.verdict, r.why]; } return ['', r.verdict, r.why]; };
const boot = { running: true, ready: false, render: 'renderD129' }, up = { ...boot, ready: true }, off = { running: false, ready: false, render: '' };
eq('up and it stays up', run([[1000, boot], [20000, up], [49000, up], [50000, up]]), [50000, 'ok', '']);
eq('gone at once', run([[1000, off], [2000, off], [3000, off]]), [3000, 'failed', 'gone']);
eq('one look without it is not gone', run([[1000, off], [2000, boot]]), ['', 'wait', '']);
eq('gone after it was up', run([[1000, boot], [20000, up], [25000, off], [27000, off]]), [27000, 'failed', 'gone']);
eq('its launcher never up', run([[1000, boot], [179000, boot], [180000, boot]]), [180000, 'failed', 'timeout']);
eq('a slow start is not a failure', run([[1000, boot], [179000, up], [209000, up]]), [209000, 'ok', '']);
eq('down once and back', run([[1000, up], [5000, boot], [30000, up], [60000, up]]), [60000, 'ok', '']);
eq('down twice', run([[1000, up], [5000, boot], [15000, up], [20000, boot]]), [20000, 'failed', 'drops']);
eq('down once, never back', run([[1000, up], [5000, boot], [185000, boot]]), [185000, 'failed', 'timeout']);
// its launcher counts as up while nothing of Android can draw: its System UI dies over and over (a virtio-gpu without 3D)
const ui = (systemUi, more) => ({ ...up, systemUi, ...more });
eq('System UI started four times', run([[1000, ui(1750)], [6000, ui(1858)], [11000, ui(0)], [12000, ui(1963)], [17000, ui(2066)]]), [17000, 'failed', 'ui']);
eq('System UI started twice, then quiet', run([[1000, ui(1750)], [6000, ui(1858)], [31000, ui(1858)], [36000, ui(1858)]]), [36000, 'ok', '']);
eq('its services down once is not the UI\'s too', run([[1000, ui(1750)], [5000, { ...boot, systemUi: 0 }], [30000, ui(9000)], [60000, ui(9000)]]), [60000, 'ok', '']);
eq('its buffers refused', run([[1000, up], [2000, { ...up, refused: 1 }], [3000, { ...up, refused: 2 }]]), [3000, 'failed', 'buffers']);
eq('refused before this start: not its own', G.gpuWatch(G.gpuWatchStart(0, 'renderD129', 7), { ...up, refused: 8 }, 1000).verdict, 'wait');
eq('refused without the card: nothing about it', G.gpuRefused({ render: '', refused: 9 }, 0), false);
eq('paused after its start', run([[1000, ui(1750)], [9000, ui(0, { frozen: true })]]), [9000, 'ok', '']);
eq('the state file not written yet', run([[1000, { running: true, ready: false, render: '' }]]), ['', 'wait', '']);
eq('another start\'s Android (the processor)', run([[1000, { running: true, ready: true, render: '' }]]), [1000, 'other', '']);
eq('another card', run([[1000, { ...boot, render: 'renderD128' }]]), [1000, 'other', '']);
eq('without the card: up is enough', run([[1000, { ...boot, render: '' }], [30000, { ...up, render: '' }]], ''), [30000, 'ok', '']);
eq('without the card: gone too', run([[1000, off], [3000, off]], ''), [3000, 'failed', 'gone']);

// the argument
eq('arg: the card first', startArgOf({ gpu: 'renderD129', set: { locale: 'es-AR', tz: 'UTC' } }), 'gpu=renderD129 locale=es-AR tz=UTC');
eq('arg: no card, no word', startArgOf({ gpu: '', set: { locale: 'es-AR' } }), 'locale=es-AR');
eq('arg: never another shape', [startArgOf({ gpu: 'renderD129 mic=on' }), startArgOf({ gpu: 'card0' }), startArgOf({ gpu: true })], ['', '', '']);
eq('arg: refused with the language: the card stays', startRetryArg('gpu=renderD129 locale=es-AR tz=UTC', { code: 'admin.invalidArgument' }), 'gpu=renderD129');

// an app being opened waits through the second start
const lw = (switching) => { let w = launchWaitStart(0), v = ''; for (const now of [1000, 2000, 3000, 9000, 20000]) { const r = launchWait(w, now === 1000 ? { running: true } : { running: false, switching }, now); w = r.w; v = r.verdict; if (v !== 'wait') return `${v}@${now}`; } return v; };
eq('launch: Android stopped for good', lw(false), 'stopped@9000');
eq('launch: started again without the card', lw(true), 'wait');

// what Settings shows
eq('in use', [G.gpuInUse({ running: false }), G.gpuInUse({ running: true, render: '' }), G.gpuInUse({ running: true, render: 'renderD129' })], ['', 'cpu', 'card']);
eq('the note', [G.gpuNote(plan({})), G.gpuNote(plan({ choice: 'cpu' })), G.gpuNote(plan({ failed: mark })), G.gpuNote(cpu('driver'))], ['', '', 'failed', 'driver']);
eq('restart needed', [G.gpuRestartNeeded({ running: true, render: 'renderD129' }, plan({ choice: 'cpu' })), G.gpuRestartNeeded({ running: true, render: '' }, plan({})),
  G.gpuRestartNeeded({ running: true, render: 'renderD129' }, plan({})), G.gpuRestartNeeded({ running: false }, plan({}))], [true, true, false, false]);

console.log(`android-gpu-model-test: ${n} checks, ${bad} failed`);
process.exit(bad ? 1 : 0);
