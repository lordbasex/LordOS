// Lord Celeste's geometry, hover edges and launcher calculator (themes/celeste/model.js), and its theme.json options as
// Settings reads them (sdk/thememeta.js). node server/tests/celeste_model_test.mjs
import fs from 'node:fs';
import { FRAME, BAR_W, GAP, F, frameGeom, workArea, drawerRect, hiddenOffset, hoverZone, DWELL, outside, calc, hoverObstacles, EDGE_MARGIN } from '../../themes/celeste/model.js';
import { deskGridOf, blockedCells, cellRect, ICON_SIZES, MARGIN } from '../../sdk/deskiconsmodel.js';
import { cleanThemeMeta } from '../../sdk/thememeta.js';

let ok = 0;
const eq = (name, a, b) => { if (JSON.stringify(a) !== JSON.stringify(b)) { console.log(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); process.exitCode = 1; } else ok++; };

const d = { id: 1, x: 0, y: 0, w: 1920, h: 1080 };
const d2 = { id: 2, x: 1920, y: 0, w: 1280, h: 1024 };

// the frame: the bar on the left, mirrored to the right in right-to-left languages
eq('ltr bar', frameGeom(d, false).bar, { x: 0, y: FRAME, w: BAR_W, h: 1080 - 2 * FRAME });
eq('ltr inner', frameGeom(d, false).inner, { x: BAR_W, y: FRAME, w: 1920 - BAR_W - FRAME, h: 1080 - 2 * FRAME });
eq('rtl bar', frameGeom(d, true).bar.x, 1920 - BAR_W);
eq('rtl inner', frameGeom(d, true).inner.x, FRAME);
eq('second display', frameGeom(d2, false).bar.x, 1920);
eq('no display', frameGeom(null, false), null);

// windows go inside the frame with a gap; a display without a frame keeps all of it
eq('work area', workArea(d, true, false), { x: BAR_W + GAP, y: FRAME + GAP, w: 1920 - BAR_W - FRAME - 2 * GAP, h: 1080 - 2 * FRAME - 2 * GAP });
eq('work area rtl', workArea(d, true, true).x, FRAME + GAP);
eq('no frame', workArea(d2, false, false), { x: 1920, y: 0, w: 1280, h: 1024 });

// drawers: dashboard top centre, launcher bottom centre, session and sidebar at the end edge
const inner = frameGeom(d, false).inner;
const dash = drawerRect('dash', inner, false);
eq('dash edge', [dash.edge, dash.y, dash.x + dash.w / 2], ['top', inner.y, inner.x + inner.w / 2]);
const l = drawerRect('launcher', inner, false, 200);
eq('launcher bottom', [l.edge, l.y + l.h], ['bottom', inner.y + inner.h]);
eq('session at the end', drawerRect('session', inner, false).x + drawerRect('session', inner, false).w, inner.x + inner.w);
const innerR = frameGeom(d, true).inner;
eq('session rtl at the start', drawerRect('session', innerR, true).x, innerR.x);
eq('sidebar rtl', drawerRect('sidebar', innerR, true).x, innerR.x);
eq('unknown drawer', drawerRect('nope', inner, false), null);
eq('narrow display', drawerRect('dash', { x: 0, y: 0, w: 400, h: 300 }, false).w <= 400 - 2 * F, true);
eq('hidden top', hiddenOffset(dash, false), { x: 0, y: -(dash.h + F) });
eq('hidden end ltr', hiddenOffset(drawerRect('sidebar', inner, false), false).x > 0, true);
eq('hidden end rtl', hiddenOffset(drawerRect('sidebar', innerR, true), true).x < 0, true);

// hover edges: only pushed against the display's edge, near their spot
const cx = inner.x + inner.w / 2, cy = inner.y + inner.h / 2;
eq('top centre', hoverZone(cx, 0, d, false), 'dash');
eq('top, off centre', hoverZone(inner.x + 10, 0, d, false), null);
eq('a pixel below the top', hoverZone(cx, 3, d, false), null);
eq('bottom centre', hoverZone(cx, 1079, d, false), 'launcher');
eq('right middle', hoverZone(1919, cy, d, false), 'session');
eq('right, inside the frame only', hoverZone(1915, cy, d, false), null);
eq('right top', hoverZone(1919, inner.y + 40, d, false), 'sidebar');
eq('rtl: left middle', hoverZone(0, cy, d, true), 'session');
eq('rtl: right middle is the bar', hoverZone(1919, cy, d, true), null);
eq('another display', hoverZone(cx, 0, d2, false), null);
eq('session waits longest', Math.max(...Object.values(DWELL)), DWELL.session);
eq('outside', [outside(0, 0, { x: 10, y: 10, w: 5, h: 5 }), outside(12, 12, { x: 10, y: 10, w: 5, h: 5 }), outside(5, 12, { x: 10, y: 10, w: 5, h: 5 }, 6)], [true, false, false]);

// the calculator: arithmetic only
eq('calc', calc('2*(3+4)'), 14);
eq('calc power', calc('2^10'), 1024);
eq('calc comma', calc('1,5+1'), 2.5);
eq('calc x', calc('3x3'), 9);
eq('calc letters', calc('alert(1)'), null);
eq('calc unbalanced', calc('(1+2'), null);
eq('calc divide by zero', calc('1/0'), null);
eq('calc too deep', calc('('.repeat(40) + '1' + ')'.repeat(40)), null);
eq('calc too long', calc('1+'.repeat(150) + '1'), null);

// the desktop icons keep clear of the hover edges: a strip along the work area facing each zone, mirrored in RTL
const wa = workArea(d, true, false), war = workArea(d, true, true);
const hob = hoverObstacles(d, false, wa), hobR = hoverObstacles(d, true, war);
eq('hover obstacles: four', hob.length, 4);
eq('hover obstacles inside the work area', hob.every((r) => r.x >= wa.x && r.y >= wa.y && r.x + r.w <= wa.x + wa.w && r.y + r.h <= wa.y + wa.h), true);
eq('hover obstacles: top and bottom centre', [hob[0].y, hob[1].y + hob[1].h, hob[0].x + hob[0].w / 2], [wa.y, wa.y + wa.h, Math.round(frameGeom(d, false).inner.x + frameGeom(d, false).inner.w / 2)]);
eq('hover obstacles: the end edge', [hob[2].x + hob[2].w, hob[3].x + hob[3].w], [wa.x + wa.w, wa.x + wa.w]);
eq('hover obstacles rtl: the end edge is the left', [hobR[2].x, hobR[3].x], [war.x, war.x]);
eq('hover obstacles depth: a cell and the margin', hob[0].h, 96 + EDGE_MARGIN);
eq('the margin matches the grid', EDGE_MARGIN, MARGIN);
eq('no frame, no hover obstacles', hoverObstacles(null, false, wa), []);
eq('no work area, no hover obstacles', hoverObstacles(d, false, null), []);
const tiny = { x: 0, y: 0, w: 400, h: 300 };
eq('clipped to a small work area', hoverObstacles(tiny, false, workArea(tiny, true, false)).every((r) => r.w > 0 && r.h > 0 && r.x >= workArea(tiny, true, false).x), true);
// on the grid: the start column stays free (icons start there), the cells under the zones are taken
for (const [rtl, a] of [[false, wa], [true, war], [false, workArea({ x: 0, y: 0, w: 1366, h: 768 }, true, false)], [true, workArea({ x: 0, y: 0, w: 1301, h: 777 }, true, true)]]) for (const size of ['s', 'm', 'l', 'xl']) {
  const dd = a.w > 1500 ? d : { x: 0, y: 0, w: a.w + BAR_W + FRAME + 2 * GAP, h: a.h + 2 * FRAME + 2 * GAP };
  const obs = hoverObstacles(dd, rtl, a, ICON_SIZES[size]);
  const g = deskGridOf(a, size, rtl);
  const taken = blockedCells(g, obs);
  const col0 = [...taken].filter((k) => k.startsWith('0,'));
  const tag = `${rtl ? 'rtl' : 'ltr'} ${a.w}x${a.h} ${size}`;
  eq(`start column free (${tag})`, col0.length, 0);
  const endTop = cellRect(g, g.cols - 1, 0);
  eq(`end column's top cell taken (${tag})`, obs.some((o) => o.x < endTop.x + endTop.w && endTop.x < o.x + o.w && o.y < endTop.y + endTop.h && endTop.y < o.y + o.h), true);
  eq(`a few cells taken, not a whole row (${tag})`, taken.size > 0 && taken.size < g.cols + g.rows, true);
  eq(`never the second column from the end (${tag})`, [...taken].some((k) => k.startsWith(`${g.cols - 2},`) && !k.endsWith(`,0`) && !k.endsWith(`,${g.rows - 1}`)), false);
}

// theme.json: every option survives Settings' check, with its labels in the shell catalog
const meta = JSON.parse(fs.readFileSync(new URL('../../themes/celeste/theme.json', import.meta.url), 'utf8'));
const clean = cleanThemeMeta(meta);
eq('options kept', clean.options.map((o) => o.key), ['scheme', 'surface', 'hover', 'wpEffect']);
eq('choices kept', clean.options.map((o) => (o.choices ? o.choices.length : 'toggle')), [5, 4, 'toggle', 6]);
const en = JSON.parse(fs.readFileSync(new URL('../../assets/locales/en/shell.json', import.meta.url), 'utf8'));
const labels = clean.options.flatMap((o) => [o.label, o.hint, ...(o.choices || []).map((c) => c[1])]).filter(Boolean);
eq('labels translated', labels.filter((k) => !(k.slice(6) in en)), []);
eq('community', [meta.community, meta.license], [true, 'MIT']);
eq('desktop icons off by default, no places', [clean.desktopIcons && clean.desktopIcons.default, (clean.desktopIcons && clean.desktopIcons.places || []).length], [false, 0]);
eq('small', fs.statSync(new URL('../../themes/celeste/theme.json', import.meta.url)).size < 4096, true);

console.log(`celeste-model-test: ${ok} ok`);
