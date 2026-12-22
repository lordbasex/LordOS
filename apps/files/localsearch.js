// localsearch.js — Files' search on this computer (not in a cloud account: cloud.search), as the hits come.
// The walk runs on lord-server's workers in slices (fs.searchStream → lord.fs.searchAsync): the list fills while it
// runs, and a new text, leaving the search or closing Files cancels the walk that runs.
//   const ls = createLocalSearch(fs.searchStream, () => rerender());
//   ls.run(key, root, query, opts, base)   // key '' cancels; the same key again does nothing (it runs or ran)
//   ls.get() → null | { key, base, busy, hits, stopped, ms, error }
// base: the search without what makes it run again (Files' key adds the folder's version: a file renamed, trashed or
// added); a new key with the same base searches again behind the hits shown and swaps them in when it ends.
//   ls.stop()                        // cancels what runs, keeps what was found (busy: false)

export function createLocalSearch(stream, onChange) {
  let st = null, key = '', cancel = null;
  const changed = () => { if (onChange) onChange(); };
  const stop = () => {
    if (cancel) { const c = cancel; cancel = null; c(); }
    key = '';
    if (st && st.busy) { st = { ...st, busy: false, stopped: 'cancelled' }; changed(); }
  };
  return {
    get: () => st,
    stop,
    run(k, root, query, opts, base = k) {
      if (k && k === key) return;
      const again = !!k && !!st && st.base === base && !st.busy;
      if (cancel) { const c = cancel; cancel = null; c(); }
      key = '';
      if (!k) {
        if (st && st.busy) { st = { ...st, busy: false, stopped: 'cancelled' }; changed(); }
        return;
      }
      key = k;
      let found = [];
      // searching again: the hits shown stay until the new walk ends (no flicker); a new search starts empty
      st = again ? { ...st, key: k, refreshing: true } : { key: k, base, busy: true, hits: [], stopped: null, ms: 0, error: null };
      if (!again) changed();
      const mine = () => key === k;
      cancel = stream(root, query, opts, {
        onHits: (hits) => {
          if (!mine()) return;
          if (again) { found = found.concat(hits); return; }
          st = { ...st, hits: st.hits.concat(hits) };
          changed();
        },
        onEnd: (r) => {
          if (!mine()) return;
          cancel = null;
          const e = r && r.error;
          st = { key: k, base, hits: again ? found : st.hits, busy: false, stopped: (r && r.stopped) || null, ms: (r && r.ms) || 0, error: e ? (e.message || String(e)) : null };
          changed();
        },
      });
    },
  };
}

// What the search bar says about it: '' when there is nothing to say.
export function searchNotice(st, tr, formatNumber = String) {
  if (!st || st.stopped === 'cancelled') return '';
  if (st.busy) return tr('files.searching');
  if (st.error) return '';
  if (st.stopped === 'time') return tr('files.searchStoppedTime', { seconds: formatNumber(Math.max(1, Math.round(st.ms / 1000))) });
  if (st.stopped === 'limit' || st.stopped === 'entries') return tr('files.searchMoreNotShown', { count: formatNumber(st.hits.length) });
  return '';
}
