// drag_model_test.mjs — a drag on the same disk moves, onto another one copies (sdk/dragmodel.js, 2026-12-24): links on the
// way, what isn't known yet, remote mounts never asked about, the modifiers, several items, and the desktop's icons.
import { createDragPlan, mountOf } from '../../sdk/dragmodel.js';
import { deskDropAction, placeKey } from '../../sdk/deskiconsmodel.js';

let ok = 0, bad = 0;
const eq = (label, got, want) => {
  if (JSON.stringify(got) === JSON.stringify(want)) ok++;
  else { bad++; console.log(`FAIL ${label}: ${JSON.stringify(got)} != ${JSON.stringify(want)}`); }
};
const flush = async () => { for (let i = 0; i < 12; i++) await null; };
const table = [{ path: '/' }, { path: '/home', remote: false }, { path: '/media/u/USB' }, { path: '/home/u/Cloud/One', remote: true }, { path: '/home/u/Cloud/Two', remote: true }, { path: '/media/u/Papers' }];
const remote = (p) => /^\/home\/u\/Cloud\/(One|Two)(\/|$)/.test(p);
// links: path → target; everything else is itself
const links = { '/home/u/Stick': '/media/u/USB', '/home/u/Docs2': 'Docs', '/home/u/loop': 'loop', '/home/u/Gone': '/media/u/USB/none' };
function make({ missing = [], hold = false } = {}) {
  const asked = [], wait = [];
  let known = 0;
  const d = createDragPlan({ mounts: () => table, isRemote: remote, onKnown: () => { known++; },
    statAsync: (p) => {
      asked.push(p);
      const answer = () => { if (missing.includes(p) || p.endsWith('/none')) throw new Error('gone'); return links[p] ? { path: p, link: true, target: links[p] } : { path: p, dir: true }; };
      return hold ? new Promise((res) => wait.push(() => res(answer()))) : Promise.resolve().then(answer);
    } });
  return { d, asked, wait, known: () => known };
}
const plan = async (m, paths, dir, mods) => { m.d.start(paths); m.d.plan(paths, dir, mods); await flush(); return m.d.plan(paths, dir, mods); };
const A = '/home/u/Docs/a.txt', B = '/media/u/USB/b.txt';

eq('mount: the longest', mountOf('/home/u/x', table), '/home');
eq('mount: not a name that only starts the same', mountOf('/media/u/USB2/x', table), '/');
eq('mount: no table', mountOf('/x', []), null);

eq('same disk: moves', await plan(make(), [A], '/home/u/Pics'), { move: true, paths: [A] });
eq('to a USB stick: copies', (await plan(make(), [A], '/media/u/USB/in')).move, false);
eq('from a USB stick: copies', (await plan(make(), [B], '/home/u')).move, false);
eq('inside the stick: moves', (await plan(make(), [B], '/media/u/USB/in')).move, true);
eq('to an open safe: copies', (await plan(make(), [A], '/media/u/Papers')).move, false);
eq('to a Cloud account: copies', (await plan(make(), [A], '/home/u/Cloud/One/x')).move, false);
eq('inside a Cloud account: moves', (await plan(make(), ['/home/u/Cloud/One/f'], '/home/u/Cloud/One/x')).move, true);
eq('from one account to another: copies', (await plan(make(), ['/home/u/Cloud/One/f'], '/home/u/Cloud/Two')).move, false);
{
  const m = make();
  await plan(m, ['/home/u/Cloud/One/f'], '/home/u/Cloud/Two/x');
  eq('a remote place is never asked about', m.asked, []);
}
eq('a folder that is a link to the stick: copies', (await plan(make(), [A], '/home/u/Stick')).move, false);
eq('a folder that is a link on the same disk: moves', (await plan(make(), [A], '/home/u/Docs2')).move, true);
eq('from inside a link to the stick, onto the stick: moves', (await plan(make(), ['/home/u/Stick/x'], '/media/u/USB/in')).move, true);
eq('a disk\'s own folder dragged: copies', (await plan(make(), ['/media/u/USB'], '/home/u')).move, false);
eq('a loop of links: copies', (await plan(make(), [A], '/home/u/loop')).move, false);
eq('a link to nothing: copies', (await plan(make(), [A], '/home/u/Gone')).move, false);
eq('a folder that can\'t be read: copies', (await plan(make({ missing: ['/home/u/Pics'] }), [A], '/home/u/Pics')).move, false);
{
  const m = make({ hold: true });
  m.d.start([A]);
  eq('not known yet: copies', m.d.plan([A], '/home/u/Pics').move, false);
  for (const w of m.wait) w();
  await flush();
  eq('known: said, and it moves', [m.known() > 0, m.d.plan([A], '/home/u/Pics').move], [true, true]);
  eq('asked once per folder', m.asked, ['/home/u/Docs', '/home/u/Pics']);
}
// modifiers
eq('⌥ copies on the same disk', await plan(make(), [A], '/home/u/Pics', { alt: true }), { move: false, paths: [A] });
eq('Shift moves to another disk', await plan(make(), [A], '/media/u/USB', { shift: true }), { move: true, paths: [A] });
eq('both: copies', (await plan(make(), [A], '/home/u/Pics', { alt: true, shift: true })).move, false);
// several items
eq('one from another disk: all are copied', await plan(make(), [A, B], '/home/u/Pics'), { move: false, paths: [A, B] });
eq('all from the same disk: moved', (await plan(make(), [A, '/home/u/z'], '/home/u/Pics')).move, true);
eq('what is there already stays out', await plan(make(), [A, B], '/home/u/Docs'), { move: false, paths: [B] });
eq('onto its own folder: nothing', (await plan(make(), [A], '/home/u/Docs')).paths, []);
eq('onto its own folder with ⌥: a duplicate', await plan(make(), [A], '/home/u/Docs', { alt: true }), { move: false, paths: [A] });

// the desktop's icons, both ways into a folder
const root = {};
const desk = { kind: 'desk', root };
const item = { key: 'note.txt', name: 'note.txt', path: '/home/u/Desktop/note.txt' };
const drop = async (o, mods) => { const m = make(); const go = () => deskDropAction({ dk: 'D', fromDk: 'D', items: [item], plan: (p, d) => m.d.plan(p, d, mods), ...o }); go(); await flush(); return go(); };
eq('an icon onto a folder icon: moves', (await drop({ target: desk, hit: { key: 'P', dir: true, path: '/home/u/Desktop/P' } })).move, true);
eq('an icon onto a disk: copies', (await drop({ target: desk, hit: { key: placeKey('disk:/media/u/USB'), place: 'drive', path: '/media/u/USB' } })).move, false);
eq('an icon onto a disk with Shift: moves', (await drop({ target: desk, hit: { key: placeKey('disk:/media/u/USB'), place: 'drive', path: '/media/u/USB' } }, { shift: true })).move, true);
eq('an icon into Files on the stick: copies', (await drop({ target: { kind: 'dir', dir: '/media/u/USB/in' } })).move, false);
eq('an icon into Files on the same disk: moves', (await drop({ target: { kind: 'dir', dir: '/home/u/Docs' } })).move, true);
eq('the Trash stays the Trash', (await drop({ target: { kind: 'trash' } })).do, 'trash');

console.log(`drag-model-test: ${ok} ok, ${bad} failed`);
if (bad) process.exit(1);
