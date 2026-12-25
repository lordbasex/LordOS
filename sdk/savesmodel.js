// savesmodel.js — what is still being written: which paths, and the wait for them (sdk/fs.js, docs/FILES.md "Saving").
// Pure (node: server/tests/saves_model_test.mjs).
//
//   const s = createSaves()
//   s.track(promise, path…)            it counts until the promise ends, well or not; gives the promise back
//   s.pending(test)                    how many have a path the test takes (all without one)
//   s.after(test, fn, ms)              fn() once none is left of those there are now, or ms went by: a promise of what it gives
//
// after() waits with timers only, and calls fn in the last one, not from the promise of a save: a timer runs as the run that set
// it (server/src/ui/js_prelude.h), so what an AI agent's click asked for is still the agent's when it is sent, and refused, even
// if the person pressed something meanwhile.
const LOOK_MS = 50;
export function createSaves({ setTimer = (fn, ms) => setTimeout(fn, ms), now = Date.now } = {}) {
  const live = new Set();
  const those = (test) => [...live].filter((x) => !test || x.paths.some(test));
  return {
    track(promise, ...paths) {
      const x = { paths };
      promise.then(() => { live.delete(x); }, () => { live.delete(x); });
      live.add(x);
      return promise;
    },
    pending: (test) => those(test).length,
    after(test, fn, ms = 60000) {
      const all = those(test), t0 = now();
      return new Promise((done, failed) => {
        const look = () => {
          if (all.some((x) => live.has(x)) && now() - t0 < ms) { setTimer(look, LOOK_MS); return; }
          try { done(fn()); } catch (e) { failed(e); }
        };
        look();
      });
    },
  };
}

// the paths of the disks a person can take out: where the eject and unmount actions reach
export const onDisk = (path) => /^\/(run\/)?media\//.test(String(path));
// inside a folder, or it
export const under = (dir) => (path) => !!dir && (path === dir || String(path).startsWith(`${dir}/`));
