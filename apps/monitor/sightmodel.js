// sightmodel.js — (0.8.10) whether a chart is near the part of its tab in sight (sight.js SightScroll, useInSight).
// Pure logic, tested by server/tests/monitor_tracker_test.mjs.
export const SIGHT_MARGIN = 32;

// Is a box of height boxH, top pixels from the top of the scrolled content, within margin pixels of the view (y: its
// offset, h: its height)? A view not measured yet: yes.
export function inSight(top, boxH, view, margin = SIGHT_MARGIN) {
  if (!view || !(view.h > 0)) return true;
  return top + boxH > view.y - margin && top < view.y + view.h + margin;
}
