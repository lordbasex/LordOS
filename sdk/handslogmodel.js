// handslogmodel.js — the action log as the person reads it (Settings → Artificial intelligence → Hands; docs/HANDS.md "The
// action log"; step 4 of the Hands plan). Pure: lines as lord-server wrote them (server/src/hands/handslog.h) to rows.
//
//   "<UTC time> <who> <level> <call> … <result>[ <why> <kind>]"      an agent's call (who: claude, lumo, other)
//   "<UTC time> person hands on | off | stopped <why> | level <agent> <level>"   the person's own doing
//
//   parseLogLine(line) → { time (ms, or 0), who: 'claude' | 'lumo' | 'other' | 'person', what, ok } or null
//   filterLogRows(rows, who) → the rows of one kind of agent ('all': every row; the person's own lines stay in every view,
//                              since turning Hands on or off is part of every agent's story)

const WHO = new Set(['claude', 'lumo', 'other', 'person']);
const TIME = /^(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2}):(\d{2})Z$/;

export function parseLogLine(line) {
  if (typeof line !== 'string' || line.length > 1024) return null;
  const sp = line.indexOf(' ');
  if (sp < 1) return null;
  const m = TIME.exec(line.slice(0, sp));
  const rest = line.slice(sp + 1).trim();
  const sp2 = rest.indexOf(' ');
  const who = sp2 > 0 ? rest.slice(0, sp2) : rest;
  if (!m || !WHO.has(who) || sp2 < 1) return null;
  let what = rest.slice(sp2 + 1);
  if (who === 'person') what = what.replace(/^hands /, '');
  // an agent's line ends with its result ("ok"), or with "refused <why> <kind>" and the like: what isn't a plain ok is
  // marked (the last word, so a button named "refused" changes nothing)
  const ok = who === 'person' ? true : what.endsWith(' ok');
  return { time: Date.UTC(+m[1], +m[2] - 1, +m[3], +m[4], +m[5], +m[6]), who, what, ok };
}

export function filterLogRows(rows, who = 'all') {
  const list = Array.isArray(rows) ? rows.filter(Boolean) : [];
  if (who === 'all' || !WHO.has(who)) return list;
  return list.filter((r) => r.who === who || r.who === 'person');
}
