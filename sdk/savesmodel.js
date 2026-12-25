// savesmodel.js — what is still being written: which paths, and the wait for them (sdk/fs.js, docs/FILES.md "Saving").
// Pure (node: server/tests/saves_model_test.mjs).
//
//   const s = createSaves()
//   s.track(promise, path…)            it counts until the promise ends, well or not; gives the promise back
//   s.pending(test)                    how many have a path the test takes (all without one)
//   s.settled(test, ms)                a promise of true when none is left of those there are now, of false when ms went by first
export function createSaves({ setTimer = setTimeout, clearTimer = clearTimeout } = {}) {
  const live = new Set();
  const those = (test) => [...live].filter((x) => !test || x.paths.some(test));
  return {
    track(promise, ...paths) {
      const x = { paths };
      x.end = promise.then(() => { live.delete(x); }, () => { live.delete(x); });
      live.add(x);
      return promise;
    },
    pending: (test) => those(test).length,
    settled(test, ms = 60000) {
      const all = those(test);
      if (!all.length) return Promise.resolve(true);
      let timer = null;
      return Promise.race([Promise.all(all.map((x) => x.end)).then(() => true), new Promise((done) => { timer = setTimer(() => done(false), ms); })])
        .finally(() => clearTimer(timer));
    },
  };
}

// the paths of the disks a person can take out: where the eject and unmount actions reach
export const onDisk = (path) => /^\/(run\/)?media\//.test(String(path));
// inside a folder, or it
export const under = (dir) => (path) => !!dir && (path === dir || String(path).startsWith(`${dir}/`));
