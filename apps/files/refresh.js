// refresh.js — Files' Refresh (GitHub #602): every folder on the screen listed again now: the shown one, the list's unfolded
// ones and the column view's. Each keeps showing its last listing until the new one is in, so the selection and the scroll
// stay. A local folder or a network share is just listed again (remotedirs.js). A Cloud account's is asked of the provider
// first (cloud.browse with force, docs/CLOUD.md 7.3), which says it is done by raising the account's `listed`, once per
// folder asked for; only then is there something new to list. While one runs, another press does nothing.
// Pure logic: tests/files_refresh_test.mjs.

export const MAX_REFRESH = 16;          // folders per press (lord-server keeps that many waiting, CLOUD_ASK_MAX)
export const REFRESH_WAIT_MS = 60000;   // a provider that doesn't answer: stop waiting for it

// what a press asks for. dirs: the folders on screen, the shown one first; accountOf(dir): its Cloud account or null
export function askRefresh(dirs, accountOf, now) {
  const local = [], cloud = [], upto = {};
  for (const d of [...new Set(dirs)].slice(0, MAX_REFRESH)) {
    const a = accountOf(d);
    if (!a) { local.push(d); continue; }
    cloud.push(d);
    upto[a.id] = (upto[a.id] ?? (a.listed || 0)) + 1;
  }
  return { local, cloud, upto, at: now };
}

// has every account answered (or gone, or taken too long)?
export function cloudAnswered(ask, accounts, now) {
  if (now - ask.at >= REFRESH_WAIT_MS) return true;
  return Object.entries(ask.upto).every(([id, n]) => {
    const a = (accounts || []).find((x) => x.id === id);
    return !a || (a.listed || 0) >= n;
  });
}
