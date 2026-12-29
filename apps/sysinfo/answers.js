// answers.js — Share on GitHub's optional questions (0.8.10.6, docs/HARDWARE-REPORT.md "Seen by the person"): what only
// a person can tell. LordOS knows that a part has a driver, not that the speakers sound or the camera shows a picture.
// Pure functions with no UI and no SDK, tested by server/tests/hwreport_test.mjs; the workflow's checker uses them too.
//
// Every question starts at "Didn't try", which isn't an answer: only "yes" and "no" reach the report, in a key of their
// own (seenByPerson), apart from `compatibility`, which is what was detected. With no answer the key is left out, so
// such a report is exactly what older checkers know. An answer is the person's own: never an AI agent's (index.jsx).

export const QUESTIONS = ['speakers', 'headphones', 'microphone', 'camera', 'keyboardLight', 'touchBar', 'wake'];
export const ANSWERS = ['yes', 'no'];

const LAPTOP = ['laptop', 'handheld', 'tablet'];

// The questions for this computer: only the parts it has or may have. report: lord.sysinfo.report(); compat: model.js
// compatibility(report). [{ id, hint }]; hint: 'noDriver' (it is there, without a driver), 'notDetected' (a laptop may
// have one that nothing found), { wakes: n } or null.
export function questionsFor(report, compat = []) {
  const r = report || {}, m = r.machine || {}, parts = r.parts || {};
  const state = Object.fromEntries((compat || []).map((c) => [c.id, c.state]));
  const laptop = LAPTOP.includes(m.chassis);
  const virtual = !!m.virtualization;
  const out = [];
  const add = (id, hint = null) => out.push({ id, hint });

  // sound: a card with a driver, or one in the PCI list without it (class 04 01, 04 03); a laptop has it anyway
  const cards = (r.audio || []).length > 0;
  const bare = (r.pci || []).some((p) => /^040[13]/.test(p.class || ''));
  if (cards || bare || laptop) for (const id of ['speakers', 'headphones', 'microphone']) add(id, cards ? null : bare ? 'noDriver' : 'notDetected');

  if (parts.cameras > 0) add('camera');
  else if (state.camera === 'no') add('camera', 'noDriver');
  else if (laptop && !virtual) add('camera', 'notDetected');

  if (parts.keyboardLight) add('keyboardLight');
  else if (laptop && !virtual) add('keyboardLight', 'notDetected');

  if (typeof parts.touchBar === 'boolean') add('touchBar', parts.touchBar ? null : 'noDriver');

  // sleep: a virtual machine and a board without firmware for it have none to try
  if (!virtual && m.firmware !== 'dt') add('wake', parts.wakes > 0 ? { wakes: parts.wakes } : null);
  return out;
}

// What goes into the report: the "yes" and "no" given to questions that were asked, in their order; null with none.
export function seenSection(answers, questions = QUESTIONS.map((id) => ({ id }))) {
  const out = {};
  for (const id of QUESTIONS) {
    if (!questions.some((q) => q.id === id)) continue;
    const a = answers && Object.prototype.hasOwnProperty.call(answers, id) ? answers[id] : null;
    if (ANSWERS.includes(a)) out[id] = a;
  }
  return Object.keys(out).length ? out : null;
}

// [id, 'yes' | 'no'] of a report's answers, for a preview or a comment; anything else in it is left out
export const seenRows = (seen) => Object.entries(seenSection(seen) || {});
