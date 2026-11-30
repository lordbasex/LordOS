// window_corners_test.mjs — the radius a window's frame is drawn with (sdk/cornermodel.js, used by <WindowShell>; 0.8.9.6.3
// QA; 2026-11-29 rule "redondear según el tema"): a Linux app with its own frame (Chrome with its tabs in the title
// bar) rounded like the theme's frames, a maximized or snapped window keeping the style's corners (square only in a
// square style), fullscreen always square, through maximize/restore cycles.
//
//   node tests/window_corners_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const { frameRadius, floatsInDisplay, DEFAULT_WINDOW_RADIUS } = await import(path.join(here, '../../sdk/cornermodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  if (got !== want) { bad++; console.log(`FAIL ${name}: got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`); }
};

const display = { x: 0, y: 0, w: 1280, h: 800 };
const placed = { x: 256, y: 160, w: 640, h: 400 };
const flowMax = { x: 0, y: 28, w: 1280, h: 690 };       // Flow: under the menu bar, above the Dock, both sides flush
const celesteMax = { x: 64, y: 18, w: 1198, h: 764 };   // Celeste: a gap on all four sides
const meridianMax = { x: 0, y: 56, w: 1280, h: 744 };

eq('a placed window floats', floatsInDisplay(placed, display), true);
eq('Flow maximized touches the sides', floatsInDisplay(flowMax, display), false);
eq('Celeste maximized floats', floatsInDisplay(celesteMax, display), true);
eq('Meridian maximized touches', floatsInDisplay(meridianMax, display), false);
eq('no display: not floating', floatsInDisplay(placed, null), false);
eq('a second display to the right', floatsInDisplay({ x: 1300, y: 20, w: 600, h: 400 }, { x: 1280, y: 0, w: 1920, h: 1080 }), true);
eq('flush on the second display', floatsInDisplay({ x: 1280, y: 20, w: 600, h: 400 }, { x: 1280, y: 0, w: 1920, h: 1080 }), false);

// the theme's own value is kept
eq('framed, theme radius', frameRadius({ given: 12, frame: placed }), 12);
eq('framed square theme', frameRadius({ given: 0, frame: placed }), 0);
eq('a theme that rounds a maximized one keeps it', frameRadius({ given: 6, maximized: true, frame: flowMax, display }), 6);
eq('a theme that sends its radius while maximized', frameRadius({ given: 12, maximized: true, frame: flowMax, display }), 12);
eq('a theme that sends its radius while snapped', frameRadius({ given: 8, snapped: 'left', frame: { x: 0, y: 0, w: 640, h: 760 }, display }), 8);

// maximized and snapped keep the style's corners, flush with the screen's edges or with a gap all around
eq('maximized flush (Flow), theme still sends 0', frameRadius({ given: 0, maximized: true, frame: flowMax, display, remembered: 12, themeRadius: 12 }), 12);
eq('maximized Meridian, theme still sends 0', frameRadius({ given: 0, maximized: true, frame: meridianMax, display, remembered: 12, themeRadius: 12 }), 12);
eq('Celeste maximized: its own radius', frameRadius({ given: 0, maximized: true, frame: celesteMax, display, remembered: 16, themeRadius: 16 }), 16);
eq('Celeste snapped: its own radius', frameRadius({ given: 0, snapped: 'left', frame: { x: 64, y: 18, w: 590, h: 764 }, display, remembered: 16 }), 16);
eq('tiled half flush: the style radius', frameRadius({ given: 0, snapped: 'right', frame: { x: 640, y: 28, w: 640, h: 690 }, display, remembered: 8, themeRadius: 8 }), 8);
eq('opened maximized: the theme radius', frameRadius({ given: 0, maximized: true, frame: flowMax, display, themeRadius: 16 }), 16);
eq('the window\'s own radius wins over the theme\'s', frameRadius({ given: 0, maximized: true, remembered: 10, themeRadius: 16 }), 10);
eq('nothing known: square stays', frameRadius({ given: 0, maximized: true, frame: celesteMax, display }), 0);

// a style whose radius is 0 stays square in every state
eq('square style placed', frameRadius({ given: 0, frame: placed, themeRadius: 0 }), 0);
eq('square style maximized', frameRadius({ given: 0, maximized: true, frame: flowMax, display, remembered: 0, themeRadius: 0 }), 0);
eq('square style snapped', frameRadius({ given: 0, snapped: 'left', remembered: 0, themeRadius: 0 }), 0);
eq('square style opened maximized', frameRadius({ given: 0, maximized: true, themeRadius: 0 }), 0);

// fullscreen: always square, edge to edge, whatever the theme sends
eq('fullscreen: square', frameRadius({ given: 0, fullscreen: true, maximized: true, frame: celesteMax, display, remembered: 16 }), 0);
eq('fullscreen with the theme\'s radius: square', frameRadius({ given: 12, fullscreen: true, frame: display, display, remembered: 12, themeRadius: 12 }), 0);
eq('fullscreen snapped: square', frameRadius({ given: 8, fullscreen: true, snapped: 'left', themeRadius: 8 }), 0);

// a Linux app with its own frame (no radius given by the theme)
eq('csd: the theme radius', frameRadius({ csd: true, frame: placed, themeRadius: 16 }), 16);
eq('csd: 12 before any frame was seen', frameRadius({ csd: true, frame: placed }), DEFAULT_WINDOW_RADIUS);
eq('csd in a square theme', frameRadius({ csd: true, frame: placed, themeRadius: 0 }), 0);
eq('csd maximized flush (Chrome)', frameRadius({ csd: true, maximized: true, frame: flowMax, display, themeRadius: 12 }), 12);
eq('csd maximized with a gap', frameRadius({ csd: true, maximized: true, frame: celesteMax, display, themeRadius: 16 }), 16);
eq('csd maximized: its own radius first', frameRadius({ csd: true, maximized: true, remembered: 10, themeRadius: 16 }), 10);
eq('csd snapped', frameRadius({ csd: true, snapped: 'left', themeRadius: 8 }), 8);
eq('csd maximized in a square theme', frameRadius({ csd: true, maximized: true, themeRadius: 0 }), 0);
eq('csd fullscreen', frameRadius({ csd: true, fullscreen: true, frame: display, display, themeRadius: 12 }), 0);
eq('csd: the theme chose square', frameRadius({ given: 0, csd: true, frame: placed, themeRadius: 12 }), 0);
eq('csd: the theme chose square, maximized', frameRadius({ given: 0, csd: true, maximized: true, remembered: 0, themeRadius: 12 }), 0);
eq('csd: the theme chose its radius', frameRadius({ given: 10, csd: true, frame: placed, themeRadius: 12 }), 10);

// maximize/restore cycles: the window's state alone decides, never what the previous step left. `given` is what the
// themes send now (the style's radius in every state but fullscreen) and what an old community theme sends (0 maximized).
const cycle = [false, true, false, true, false];
for (const [label, frameOf, given, want, themeR] of [
  ['Terminal in Flow', (m) => (m ? flowMax : placed), () => 12, () => 12, 12],
  ['Terminal in an old theme (0 when maximized)', (m) => (m ? flowMax : placed), (m) => (m ? 0 : 12), () => 12, 12],
  ['Terminal in Celeste', (m) => (m ? celesteMax : placed), (m) => (m ? 0 : 16), () => 16, 16],
  ['Terminal in a square style', (m) => (m ? flowMax : placed), () => 0, () => 0, 0],
  ['Chrome (csd) in Flow', (m) => (m ? flowMax : placed), () => undefined, () => 12, 12],
  ['Chrome (csd) in Meridian', (m) => (m ? meridianMax : placed), () => undefined, () => 12, 12],
  ['Chrome (csd) in a square style', (m) => (m ? flowMax : placed), () => 0, () => 0, 12],
]) {
  let remembered;
  cycle.forEach((m, i) => {
    const csd = label.includes('csd');
    const r = frameRadius({ given: given(m), csd, maximized: m, frame: frameOf(m), display: m ? display : null, remembered, themeRadius: themeR });
    if (!m) remembered = r;
    eq(`${label}, step ${i} (${m ? 'maximized' : 'restored'})`, r, want(m));
  });
}

console.log(`${n - bad}/${n} window corner checks passed`);
if (bad) process.exit(1);
