// screencast_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the ScreenCast chooser
// (sdk/screencast.jsx) rendered through runtime/index.js with the same stub `lord`, fed the hw events portal.c sends:
// the app's verified name and the displays show, a sender lord-server couldn't verify is an unknown program with a
// warning and never the name its process gives itself, a picture is asked for each only while it is up, one click on a
// picture shares it (not one meant for what was under the chooser), several need Share, Cancel sends nothing, the first
// request of a program asks only yes or no about it, with no list and no picture, its no is said in a notice, a request closed by the app takes the chooser
// away, and every picture is closed with it. A row of quick clicks answers nothing, on the question's buttons either; the
// list doesn't move while the chooser is up; a remote viewer's or an agent's answer leaves it there and says why. Prints one line per check: "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { ScreenCastPrompt, ShotOverlay, castEvent, castRuns, castNames, shotTaken } from '../../sdk/screencast.jsx';
import { CAST_GUARD_MS } from '../../sdk/screencastmodel.js';
import { windows, wm } from '../../sdk/windows.js';
import { enableShellLayers } from '../../sdk/layers.js';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const calls = { whole: [], allow: [], refused: [], cast: [], thumbs: [], closed: [], shot: [], color: [] };
let thumbId = 100;
lord.portal = {
  cast: (id, sources) => { calls.cast.push([id, sources]); },
  castAllow: (id, yes) => { calls.allow.push([id, yes]); },
  castThumb: (id, src) => { calls.thumbs.push([id, src]); return ++thumbId; },
  castShown: () => {},
  castStop: () => {},
  shot: (id, src, path) => { calls.shot.push([id, src, path]); },
  color: (id, p) => { calls.color.push([id, p]); },
};
lord.media = { close: (id) => { calls.closed.push(id); } };

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const textId = (s) => [...texts].find(([id, x]) => x === s && inTree(id))?.[0];
const shows = (s) => !!textId(s);
// lord-server hits the <Text>, not its raw text node
const click = async (id) => { const t = parents.get(id) || id; __lordEvent('down', t, 5, 5, 0); __lordEvent('up', t, 5, 5, 0); await flush(); };

// as sdk/hardware.jsx names a verified app (its launcher's scope)
castNames({ app: (p) => (p.who === 'desktop:meetclient' ? 'Meet Client' : p.who), shotPath: () => '/home/x/Pictures/Screenshots/Shot.png',
  whole: (id, who) => { calls.whole.push(`${id} ${who}`); },
  refused: (who, why) => { calls.refused.push(why ? `${who} ${why}` : who); } });
const settle = (ms = 120) => new Promise((res) => setTimeout(res, CAST_GUARD_MS + ms));
const pause = (ms) => new Promise((res) => setTimeout(res, ms));
enableShellLayers();
rt.render(h(React.Fragment, null, h(ScreenCastPrompt), h(ShotOverlay)));
await flush();
check('nothing before a request', !shows('Share'));

castEvent('portal-cast', { id: 7, monitor: true, window: false, multiple: false, who: 'desktop:meetclient' });
await flush();
check('the verified app is named', shows('Which screen do you want to show?') && shows('Click one and Meet Client starts to see it.'), [...texts.values()].join(' | '));
check('no warning for a verified app', !shows('The system can’t tell which program is asking. Share only if you just asked a program to share your screen.'));
check('the display is offered', shows('Whole screen'));
check('no window section when only screens were asked', !shows('Open windows'));
check('a picture asked for the display, for this request', calls.thumbs.length === 1 && calls.thumbs[0][0] === 7 && calls.thumbs[0][1].display === 0,
  JSON.stringify(calls.thumbs));
check('no Share: a click is enough', !shows('Share'));
await click(textId('Whole screen'));
check('a click as the chooser comes up was meant for something else', calls.cast.length === 0 && shows('Whole screen'), JSON.stringify(calls.cast));
await settle();
await click(textId('Whole screen'));
check('a click on the display shares it', calls.cast.length === 1 && calls.cast[0][0] === 7 && JSON.stringify(calls.cast[0][1]) === '[{"display":0}]',
  JSON.stringify(calls.cast));
check('the chooser goes after the answer', !shows('Cancel'));
check('its pictures are closed', calls.closed.includes(101), JSON.stringify(calls.closed));

castEvent('portal-cast', { id: 8, monitor: true, window: true, multiple: true, who: '', comm: 'Meet Client' });
await flush();
check('an unverified sender is an unknown program', shows('An unknown program wants to see your screen'), [...texts.values()].join(' | '));
check('with the warning', shows('The system can’t tell which program is asking. Share only if you just asked a program to share your screen.'));
check('never the name its process gives itself', ![...texts].some(([id, x]) => inTree(id) && x.includes('Meet Client')));
check('windows asked: the section, empty', shows('Open windows') && shows('No windows are open.'));
check('several: the other text', shows('Pick the screens and windows to share. The app sees only those, until you stop sharing.'));
await settle();
await click(textId('Share'));
await click(textId('Whole screen'));
check('several: neither Share with nothing picked nor a pick alone answers', calls.cast.length === 1, JSON.stringify(calls.cast));
await click(textId('Cancel'));
check('Cancel answers with nothing', calls.cast.length === 2 && calls.cast[1][0] === 8 && calls.cast[1][1] === null, JSON.stringify(calls.cast));

castEvent('portal-cast', { id: 9, monitor: true, window: false, multiple: false, who: '', comm: 'x' });
await flush();
castEvent('portal-cast-gone', { id: 3 });
await flush();
check('an unknown program, one source: a click too, and the warning', !shows('Share') && shows('Click one and the program starts to see it.') && shows('An unknown program wants to see your screen'));
check('another request\'s close leaves it', shows('Cancel'));
castEvent('portal-cast-gone', { id: 9 });
await flush();
check('the app closed its request: the chooser goes', !shows('Cancel'));
check('no answer for it', calls.cast.length === 2);

// the first time a program lord-server can tell asks: yes or no about the program, and nothing of the screen
const FIRST = 'Allow Meet Client to share your screen?';
const seenThumbs = calls.thumbs.length;
castEvent('portal-cast', { id: 11, monitor: true, window: false, multiple: false, who: 'desktop:meetclient', first: true });
await flush();
check('first: the question, with the program\'s name', shows(FIRST) && shows('You choose what to show each time.') && shows('Allow') && shows('Don’t allow'), [...texts.values()].join(' | '));
check('first: no list and no picture', !shows('Whole screen') && !shows('Cancel') && calls.thumbs.length === seenThumbs);
await click(textId('Allow'));
await click(textId('Don\u2019t allow'));
check('first: clicks as the question comes up were meant for something else, on both buttons', calls.allow.length === 0 && shows(FIRST), JSON.stringify(calls.allow));
// someone clicking fast at that spot since before it: none of the row answers, however long it goes on
for (let i = 0; i < 6; i++) { await pause(CAST_GUARD_MS / 3); await click(textId('Allow')); }
check('first: nor does a row of quick clicks that goes on', calls.allow.length === 0 && shows(FIRST), JSON.stringify(calls.allow));
await settle();
await click(textId('Allow'));
check('first: Allow says yes about the program, and shares nothing', JSON.stringify(calls.allow) === '[[11,true]]' && calls.cast.length === 2, JSON.stringify(calls));
check('first: then the same request\'s chooser, with its picture', !shows(FIRST) && shows('Which screen do you want to show?') && calls.thumbs.length === seenThumbs + 1 && calls.thumbs[seenThumbs][0] === 11);
await click(textId('Whole screen'));
check('first: a double click on Allow shares nothing', calls.cast.length === 2);
await settle();
await click(textId('Whole screen'));
check('first: the pick shares', calls.cast.length === 3 && calls.cast[2][0] === 11 && JSON.stringify(calls.cast[2][1]) === '[{"display":0}]', JSON.stringify(calls.cast));
castEvent('portal-cast', { id: 12, monitor: true, window: false, multiple: false, who: 'desktop:meetclient', first: true });
await flush();
await settle();
await click(textId('Don’t allow'));
check('first: Don\'t Allow answers and goes', JSON.stringify(calls.allow[1]) === '[12,false]' && calls.cast.length === 3 && !shows(FIRST) && !shows('Cancel'), JSON.stringify(calls));
check('first: and the notice says so', JSON.stringify(calls.refused) === '["desktop:meetclient"]', JSON.stringify(calls.refused));
castEvent('portal-cast-refused', { who: 'desktop:meetclient' });
check('refused later: the notice, no chooser', calls.refused.length === 2 && !shows('Cancel'));
castEvent('portal-cast', { id: 13, monitor: true, window: false, multiple: false, who: 'desktop:meetclient', first: true });
await flush();
castEvent('portal-cast-gone', { id: 13 });
await flush();
check('first: the program gave up: the question goes, no answer', !shows(FIRST) && calls.allow.length === 2);

// its pictures took a while (a slow computer, many windows): the time counts from when they are there
const thumb = lord.portal.castThumb;
lord.portal.castThumb = (id, src) => { for (const end = Date.now() + CAST_GUARD_MS; Date.now() < end;); return thumb(id, src); };
castEvent('portal-cast', { id: 60, monitor: true, window: false, multiple: false, who: 'desktop:meetclient' });
await flush();
const before60 = calls.cast.length;
await click(textId('Whole screen'));
check('a click right after the pictures came, long after the request, shares nothing', calls.cast.length === before60 && shows('Whole screen'));
castEvent('portal-cast-gone', { id: 60 });
await flush();
// the same with a frame drawn before they are: the chooser is up by then, but with nothing in it to click
const raf = globalThis.requestAnimationFrame;
globalThis.requestAnimationFrame = (fn) => { fn(); return 0; };
castEvent('portal-cast', { id: 61, monitor: true, window: false, multiple: false, who: 'desktop:meetclient' });
await flush();
await click(textId('Whole screen'));
check('nor does one after a first frame that had no pictures yet', calls.cast.length === before60 && shows('Whole screen'));
castEvent('portal-cast-gone', { id: 61 });
await flush();
globalThis.requestAnimationFrame = raf;
lord.portal.castThumb = thumb;

// ---- a no that couldn't be saved ----
lord.portal.castAllow = (id, yes) => { calls.allow.push([id, yes]); return false; };
castEvent('portal-cast', { id: 14, monitor: true, window: false, multiple: false, who: 'desktop:meetclient', first: true });
await flush(); await settle();
await click(textId('Don’t allow'));
check('unsaved: the notice says so', calls.refused.at(-1) === 'desktop:meetclient unsaved' && !shows(FIRST), JSON.stringify(calls.refused));
castEvent('portal-cast-refused', { who: '', many: true });
check('cancelled too often, by a program that can\'t be told apart: the notice', calls.refused.at(-1) === ' many', JSON.stringify(calls.refused));
castEvent('portal-cast-refused', { who: '' });
check('and nothing for no program at all', calls.refused.at(-1) === ' many');

// ---- an answer that isn't the person's at this computer ----
const WHY = 'Only someone at the computer itself can answer this, not a remote connection';
lord.portal.castMay = () => { throw Object.assign(new Error(WHY), { code: 'portal.viewer' }); };
const [allowed, shared] = [calls.allow.length, calls.cast.length];
castEvent('portal-cast', { id: 15, monitor: true, window: false, multiple: false, who: 'desktop:meetclient', first: true });
await flush(); await settle();
check('viewer: the question is seen, with no way out yet', shows(FIRST) && !shows('Cancel') && !shows(WHY));
await click(textId('Allow'));
check('viewer: Allow answers nothing, and it says why', calls.allow.length === allowed && shows(FIRST) && shows(WHY), [...texts.values()].slice(-12).join(' | '));
await settle();
await click(textId('Don’t allow'));
check('viewer: nor does Don\'t Allow', calls.allow.length === allowed && shows(FIRST));
await click(textId('Cancel'));
check('viewer: Cancel takes it away and keeps nothing', calls.allow.length === allowed && JSON.stringify(calls.cast.at(-1)) === '[15,null]' && !shows(FIRST));
castEvent('portal-cast', { id: 16, monitor: true, window: false, multiple: false, who: 'desktop:meetclient' });
await flush();
check('the next chooser starts without the reason', !shows(WHY));
await settle();
await click(textId('Whole screen'));
check('viewer: a click on the display shares nothing', calls.cast.length === shared + 1 && shows('Whole screen') && shows(WHY), JSON.stringify(calls.cast));
castEvent('portal-cast-gone', { id: 16 });
castEvent('portal-cast', { id: 17, monitor: true, window: false, multiple: false, who: 'desktop:meetclient', first: true });
await flush(); await settle();
await click(textId('Allow'));
check('viewer: a click on Allow, with its reason', shows(FIRST) && shows(WHY));
const barred = lord.portal.castMay;
lord.portal.castMay = () => true;
await settle();
await click(textId('Allow'));
check('then the person at the computer allows: the chooser, without that reason', JSON.stringify(calls.allow.at(-1)) === '[17,true]' && shows('Whole screen') && !shows(WHY), JSON.stringify(calls.allow));
lord.portal.castMay = barred;
castEvent('portal-cast-gone', { id: 17 });
castEvent('portal-shot', { id: 5, shot: true, color: true, monitor: true, window: false, multiple: false, who: '' });
await flush();
{ const hint = textId('Click a point: An unknown program gets its color. Esc cancels.') || [...texts].find(([id, x]) => /Esc/.test(x) && inTree(id))?.[0];
  check('the color overlay is up', !!hint);
  let top = parents.get(parents.get(hint)); while (parents.get(top) && !(globalThis.__lordTest.styles.get(top) || {}).cursor) top = parents.get(top);
  __lordEvent('down', top, 5, 5, 0); __lordEvent('up', top, 5, 5, 0); await flush(); }
check('viewer: a point gives no color, and it says why', calls.color.length === 0 && shows(WHY), JSON.stringify(calls.color));
castEvent('portal-shot-gone', { id: 5 });
await flush();
delete lord.portal.castMay;

// ---- the list stays as it was when it opened ----
wm.frameNode = (id) => 900 + Number(String(id).replace(/\D/g, ''));
wm.sheetNodes = () => [];
const win = (n, title) => ({ id: `w${n}`, app: 'files', title, minimized: false });
windows.set([win(1, 'Budget'), win(2, 'Holidays')]);
const order = () => ['Budget', 'Holidays', 'New one'].map((x) => [textId(x), x]).filter(([id]) => id).sort((a, b) => a[0] - b[0]).map(([, x]) => x).join();
castEvent('portal-cast', { id: 17, monitor: false, window: true, multiple: false, who: 'desktop:meetclient' });
await flush();
const cards = calls.thumbs.length;
await settle();
// one opens, another comes forward and one closes just before the click
windows.set([win(2, 'Holidays'), win(1, 'Budget'), win(3, 'New one')]);
await flush();
check('a window that opens meanwhile isn\'t in the list, and the others keep their place', !shows('New one') && shows('Budget') && shows('Holidays') && calls.thumbs.length === cards, order());
await click(textId('Holidays'));
check('the click shares the window that was there', JSON.stringify(calls.cast.at(-1)) === '[17,[{"node":902,"also":[]}]]', JSON.stringify(calls.cast.at(-1)));
castEvent('portal-cast', { id: 18, monitor: false, window: true, multiple: false, who: 'desktop:meetclient' });
await flush(); await settle();
windows.set([win(1, 'Budget'), win(3, 'New one')]);
await flush();
const n18 = calls.cast.length;
await click(textId('Holidays'));
check('a window that closed keeps its place and shares nothing', shows('Holidays') && calls.cast.length === n18);
castEvent('portal-cast-gone', { id: 18 });
await flush();
windows.set([]);

// "without asking" (Settings > Privacy): no chooser, and it is said, with the share it is about
castEvent('portal-cast-whole', { id: 41, who: 'desktop:meetclient' });
castEvent('portal-cast-whole', { id: 42, who: '' });
await flush();
check('without asking: said for that share, and nothing to answer', calls.whole.join() === '41 desktop:meetclient' && !shows('Which screen do you want to show?'), calls.whole.join());

castEvent('portal-casts', [{ id: 9, who: 'desktop:meetclient' }, { id: 10, who: '', comm: 'recorder' }]);
check('the indicator\'s list, with the verified name', castRuns.get().length === 2 && castRuns.get()[0].name === 'Meet Client', JSON.stringify(castRuns.get()));
check('and an unknown program for the other, not its process name', castRuns.get()[1].name === 'An unknown program', JSON.stringify(castRuns.get()));
castEvent('portal-casts', null);
check('an empty list', castRuns.get().length === 0);

// the Screenshot portal (approved 2026-11-22): the same chooser with Take Screenshot and Select Area…; the picture is
// asked for only after the chooser (or the overlay) is gone; PickColor is the overlay alone
castEvent('portal-shot', { id: 21, shot: true, color: false, monitor: true, window: true, multiple: false, who: 'flatpak:org.ksnip.ksnip' });
await flush();
check('shot: the title names the verified app', shows('“flatpak:org.ksnip.ksnip” wants to take a screenshot'), [...texts.values()].join(' | '));
check('shot: Select Area… and Take Screenshot', shows('Select Area…') && shows('Take Screenshot'));
await click(textId('Take Screenshot'));
check('shot: nothing with nothing picked', calls.shot.length === 0);
await click(textId('Whole screen'));
await click(textId('Take Screenshot'));
check('shot: the display picked, into a new file', calls.shot.length === 1 && calls.shot[0][0] === 21 && JSON.stringify(calls.shot[0][1]) === '{"display":0}' &&
  calls.shot[0][2] === '/home/x/Pictures/Screenshots/Shot.png', JSON.stringify(calls.shot));
check('shot: the chooser is gone', !shows('Take Screenshot'));
castEvent('portal-shot', { id: 22, shot: true, color: false, monitor: true, window: true, multiple: false, who: 'flatpak:org.ksnip.ksnip' });
await flush();
await click(textId('Select Area…'));
check('shot: Select Area… closes the chooser for the overlay', !shows('Take Screenshot') && shows('Drag over the area to give to flatpak:org.ksnip.ksnip. Esc cancels.'),
  [...texts.values()].join(' | '));
castEvent('portal-shot-gone', { id: 22 });
await flush();
check('shot: the app closed its request: the overlay goes', !shows('Drag over the area to give to flatpak:org.ksnip.ksnip. Esc cancels.'));
check('shot: no answer for it', calls.shot.length === 1);
castEvent('portal-shot', { id: 23, shot: true, color: true, monitor: true, window: false, multiple: false, who: '' });
await flush();
check('color: the overlay alone, an unknown program said so', shows('Click the color to give to An unknown program. Esc cancels.') && !shows('Take Screenshot'),
  [...texts.values()].join(' | '));
await click(textId('Click the color to give to An unknown program. Esc cancels.'));
check('color: a click answers with the point', calls.color.length === 1 && calls.color[0][0] === 23 && calls.color[0][1].x === 5 && calls.color[0][1].y === 5, JSON.stringify(calls.color));
castEvent('portal-shot-taken', { who: 'flatpak:org.ksnip.ksnip', color: false });
check('the indicator: a pill for the screenshot', shotTaken.get().length === 1 && shotTaken.get()[0].name === 'flatpak:org.ksnip.ksnip', JSON.stringify(shotTaken.get()));
