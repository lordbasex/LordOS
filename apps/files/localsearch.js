// localsearch.js — Files' search on this computer (not in a cloud account: cloud.search), as the hits come.
// The walk runs on lord-server's workers in slices (fs.searchStream → lord.fs.searchAsync): the list fills while it
// runs, and a new text, leaving the search or closing Files cancels the walk that runs.
//   const ls = createLocalSearch(fs.searchStream, () => rerender());
//   ls.run(key, root, query, opts)   // key '' cancels; the same key again does nothing (it runs or ran)
//   ls.get() → null | { key, busy, hits, stopped, ms, error }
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
    run(k, root, query, opts) {
      if (k && k === key) return;
      stop();
      if (!k) return;
      key = k;
      st = { key: k, busy: true, hits: [], stopped: null, ms: 0, error: null };
      changed();
      const mine = () => key === k;
      cancel = stream(root, query, opts, {
        onHits: (hits) => {
          if (!mine()) return;
          st = { ...st, hits: st.hits.concat(hits) };
          changed();
        },
        onEnd: (r) => {
          if (!mine()) return;
          cancel = null;
          const e = r && r.error;
          st = { ...st, busy: false, stopped: (r && r.stopped) || null, ms: (r && r.ms) || 0, error: e ? (e.message || String(e)) : null };
          changed();
        },
      });
    },
  };
}

// What the search bar says about it: '' when there is nothing to say.
export function searchNotice(st, tr, formatNumber = String) {
  if (!st) return '';
  if (st.busy) return tr('files.searching');
  if (st.error) return '';
  if (st.stopped === 'time') return tr('files.searchStoppedTime', { seconds: formatNumber(Math.max(1, Math.round(st.ms / 1000))) });
  if (st.stopped === 'limit' || st.stopped === 'entries') return tr('files.searchMoreNotShown', { count: formatNumber(st.hits.length) });
  return '';
}
