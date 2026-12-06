// deskicons.js — Lord Workspaces' part of the icons on the desktop (sdk/deskicons.jsx draws them), as plain functions
// node can test (server/tests/workspaces_model_test.mjs).
//
//   CARD_PAD                     the room kept round the empty-activity card: no icon touches it
//   cardObstacle(box, area)      the card's rectangle as an obstacle for the icons, from lord.getLayout's [x, y, w, h]
//   cardYield(at, now)           whether the card gives its room to the icons (decision D10)
//   deskLook(t)                  the icons' look from the theme's tokens

export const CARD_PAD = 8;

// The card is centred in the work area; a box that is empty, not measured yet or outside the area is no obstacle.
export function cardObstacle(box, area) {
  if (!Array.isArray(box) || box.length < 4) return null;
  const [x, y, w, h] = box.map((v) => (Number.isFinite(v) ? v : 0));
  if (!(w > 0) || !(h > 0)) return null;
  if (area && (x + w <= area.x || y + h <= area.y || x >= area.x + area.w || y >= area.y + area.h)) return null;
  return { x: Math.round(x - CARD_PAD), y: Math.round(y - CARD_PAD), w: Math.round(w + 2 * CARD_PAD), h: Math.round(h + 2 * CARD_PAD) };
}

// Decision D10: the empty-activity card stays where it fits (the icons flow round it) and gives its room to them only
// when they fill the grid. at: the number of icons at which the card gave way (null: it is shown). now: { shown (the card
// is up and is an obstacle), count (the icons that belong on this display), more (how many didn't fit) }. → the next at.
// Once the card has given way it stays away while the icons are still that many (with its room back they fit, so
// "more" alone would bring it back and send it away again on every render); it comes back when there are fewer.
export function cardYield(at, now) {
  const count = Number.isFinite(now?.count) ? now.count : 0;
  if (Number.isFinite(at)) return count >= at ? at : null;
  return now?.shown && now.more > 0 ? count : null;
}

// The icons over the wallpaper (the theme's picture is busy and mostly dark): white labels with a soft shadow, as the
// widgets' text; selected, the label on the accent with the menus' radius and the icon on a frosted chip with the
// group frame's chip radius. High contrast: pure white text on a hard black shadow and the 7:1 accent.
export function deskLook(t) {
  const acc = t.accent || '#7C5CFF';
  const a = (hex, k) => (/^#[0-9a-fA-F]{6}$/.test(hex) ? `${hex}${Math.round(k * 255).toString(16).padStart(2, '0')}` : hex);
  return {
    label: '#FFFFFF',
    labelShadow: t.contrast ? '0 1px 2px rgba(0,0,0,1)' : '0 1px 3px rgba(8,5,26,0.90)',
    labelSel: t.onAccent || '#FFFFFF',
    selFill: acc,
    selRadius: t.menuItemRadius || 7,
    iconSel: t.contrast ? 'rgba(255,255,255,0.30)' : 'rgba(255,255,255,0.18)',
    iconRadius: t.groupRadius || 12,
    hover: 'rgba(255,255,255,0.10)',
    dropFill: a(acc, 0.36),
    bandFill: a(acc, 0.18),
    bandBorder: acc,
    tileFill: t.mat?.bgStill || 'rgba(32,27,64,0.80)',
    tileText: t.frameText || '#FFFFFF',
  };
}
