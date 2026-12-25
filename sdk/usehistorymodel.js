// usehistorymodel.js — what was opened from Search, kept to put it higher next time (sdk/spotlight.js), without the disk
// or the interface: tested by server/tests/usehistory_test.mjs. Only on this computer, 300 entries at most.
//
//   const h = useHistory({ read, write, on, now })
//     read()       the file's text, or throws when there is none
//     write(text)  saves it (a promise)
//     loaded(u)    told what the file had, once (sdk/insafe.js needs it)
//     on()         whether the person lets Search remember (settings.searchHistory; Settings → Privacy)
//   h.note(key) · h.boost(key) · h.clear() → a promise, true once the saved list is empty
//
// Turned off, nothing is written down, nothing already saved is read or used, and clear() still empties the file.
export const USE_MAX = 300;

export function useHistory({ read, write, on, loaded = () => {}, now = Date.now }) {
  let usage = null;
  const load = () => {
    if (usage) return usage;
    let v = null;
    try { v = JSON.parse(read()); } catch (e) { v = null; }
    usage = v && typeof v === 'object' && !Array.isArray(v) ? v : {};
    loaded(usage);
    return usage;
  };
  return {
    note(key) {
      if (!on()) return null;
      const u = load();
      u[key] = { n: (u[key]?.n || 0) + 1, at: now() };
      const keys = Object.keys(u);
      if (keys.length > USE_MAX) for (const k of keys.sort((a, b) => u[a].at - u[b].at).slice(0, keys.length - USE_MAX)) delete u[k];
      return write(u);
    },
    boost(key) {
      if (!on()) return 0;
      const u = load()[key];
      if (!u) return 0;
      const days = (now() - u.at) / 86400000;
      return Math.min(30, u.n * 4) * Math.max(0.2, 1 - days / 30);
    },
    clear() {
      usage = {};
      let there = true;
      try { read(); } catch (e) { there = false; }
      return there ? Promise.resolve(write(usage)).then(() => true) : Promise.resolve(true);
    },
  };
}
