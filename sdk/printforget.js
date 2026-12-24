// printforget.js — what was printed and mustn't stay in the printing system: CUPS keeps each document for a day (docs/ENCRYPTED-DISKS.md section 7).
// It has no way to say it for one job, so a finished job is taken out of it afterwards. One short request at a time, a while apart: printing and cancelling
// share a few places in lord-server, and these never take them. The jobs' numbers, and nothing else, are kept in the settings until CUPS says that each is gone:
// a failure, a printing system that is stopped or the end of the session only put it off.
//   createForgetter({ ask(id) → { gone }, load(), save(ids), later(fn, ms), now() }) → { add(id), start() }
const SOON = 10000, LATE = 300000, LONG = 600000;       // every 10 s for 10 minutes, and then every 5 minutes

export function createForgetter({ ask, load, save, later, now }) {
  let since = 0, waiting = false;
  const ids = () => [...new Set((Array.isArray(load()) ? load() : []).filter((x) => Number.isInteger(x) && x > 0))];
  const drop = (id) => save(ids().filter((x) => x !== id));
  const again = () => { if (waiting || !ids().length) return; waiting = true; later(look, now() - since < LONG ? SOON : LATE); };
  async function look() {
    for (const id of ids()) {
      try { if ((await ask(id))?.gone) drop(id); } catch (e) {
        // not allowed, or not a job: it never will be
        if (e?.code === 'forbidden' || e?.code === 'bad-request') { drop(id); console.log(`print: a job stays in the printing system for its day (${e.code})`); }
      }
    }
    waiting = false;
    again();
  }
  return {
    add: (id) => { if (!Number.isInteger(id) || id <= 0) return; since = now(); if (!ids().includes(id)) save([...ids(), id].slice(-200)); again(); },
    start: () => { since = now(); again(); },
  };
}
