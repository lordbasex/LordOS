// livewatch.js — Files keeps the folders it shows up to date when something else changes them (a download, the Terminal,
// another app): read-only lord.fs.watch (server/src/fswatch.c, no file names) on the folders on screen, and a light
// listing on a timer for the shown folder only when it can't be watched.
//
//   - Watched: each window's shown folder (its active tab; a background tab is listed again when it is picked), then the
//     column view's deeper folders and the list's unfolded ones. One watch per folder for every Files window (counted by
//     who uses it), at most MAX_WATCHES for all of them: the session has 16 (fs.tooManyWatches), shared with the
//     desktop's icons, Notes and Android's received folder.
//   - Coalesced: a burst (an untar, a big copy) lists the folder again once DEBOUNCE_MS after it calms down, and at
//     least once every MAX_WAIT_MS while it lasts, never once per event.
//   - Not watched (the limit reached, or a network share, which the server refuses with fs.watchRemote because its
//     changes never reach this machine's inotify): the shown folder is listed off the thread (fs.listAsync) every
//     POLL_MS (REMOTE_POLL_MS on a share) and the window lists it again only when its names, sizes or dates changed;
//     each tick tries to watch it again first. A Cloud account's folder is not polled here: Files already lists it
//     again from rclone's listing every minute (index.jsx, cloud.browse), and every listing there costs the provider.
//   - A folder deleted or moved away (`gone`): listed again (the window says it is no longer there) and its watch let go.
//
// The window lists again by bumping its own counter (folded into index.jsx's `version`), not the shared fsVersion, so
// only that window lists again; the selection, the scroll and a rename in progress stay (they are kept by path).
// The rules are in livewatchmodel.js (pure, watch and timers injected; tests: server/tests/files_live_test.mjs).
import { useEffect, useRef, useState } from 'react';
import { fs } from '@lordos/sdk';
import { createLiveWatch, listingSignature, carryPartials, POLL_MS, REMOTE_POLL_MS } from './livewatchmodel.js';

export { carryPartials };

let shared = null;
const live = () => shared || (shared = createLiveWatch({ watch: (p, fn) => fs.watch(p, fn) }));

// dirs: the local folders on screen, the shown one first (null when the place isn't a folder); poll: { dir, remote }:
// the shown folder, listed on a timer whenever it isn't watched (remote: a network share, never watched), or null (a
// Cloud account, or not a folder).
// → a counter that grows each time they should be listed again.
export function useLiveFolders(dirs, poll) {
  const [ver, setVer] = useState(0);
  const [arm, setArm] = useState(0);        // a watched folder went away: watch again (or poll) what can be
  const owner = useRef(null);
  if (!owner.current) owner.current = {};
  const key = (dirs || []).filter(Boolean).join('\n');
  const pollKey = poll && poll.dir ? `${poll.remote ? 'r' : 'l'}${poll.dir}` : '';
  useEffect(() => () => { if (shared) shared.drop(owner.current); }, []);
  useEffect(() => {
    const me = owner.current;
    const list = key ? key.split('\n') : [];
    const fire = (gone) => { setVer((n) => n + 1); if (gone) setArm((n) => n + 1); };
    const dir = poll && poll.dir;
    let watched = false;
    try { live().want(me, list, fire); watched = !!dir && live().watched(me, dir); } catch (e) { watched = false; }
    if (!dir || watched) return undefined;
    // not watched: list it off the thread now and then, and list again in the window only when it changed
    let on = true, busy = false, last = null, timer = 0;
    const look = () => {
      if (!on || busy) return;
      if (!poll.remote && (live().retry(me), live().watched(me, dir))) { on = false; clearInterval(timer); fire(); return; }   // watched now: list once for what was missed
      busy = true;
      fs.listAsync(dir).then((entries) => listingSignature(entries), () => 'failed').then((sig) => {
        busy = false;
        if (!on) return;
        if (last !== null && sig !== last) fire();
        last = sig;
      });
    };
    look();
    timer = setInterval(look, poll.remote ? REMOTE_POLL_MS : POLL_MS);
    return () => { on = false; clearInterval(timer); };
  }, [key, pollKey, arm]);
  return ver;
}
