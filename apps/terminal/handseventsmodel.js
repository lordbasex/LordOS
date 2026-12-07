// handseventsmodel.js — what the Terminal tells Hands' events bus, its pure part (server/tests/app_hands_events_test.mjs;
// docs/HANDS.md "App events"). An agent that was let into a terminal reads "the command ended" here instead of taking
// screenshots until the prompt comes back.
//
// Nothing here carries content: a command that ended is `ok` or `failed` and nothing else (never the command, its
// output, its exit number, the folder, the host or the tab's title); a tab is only how many its window has now. The
// vault bars (a password prompt, Save to Passwords) are never told. lord-server checks every event again against the
// Terminal's closed vocabulary (server/src/hands/handsapp.c TERMINAL).
//
//   commandEvent(code)        the shell marked a command's end (its integration's exit status) → an event
//   tabCounts(wins)           state.js's windows → { wid: number of tabs }
//   tabEvents(prev, now)      two tabCounts → [events]: one per window whose count changed

const cap = (n, max) => Math.min(max, Math.max(0, Number.isFinite(n) ? Math.floor(n) : 0));

export const commandEvent = (code) => (Number.isFinite(Number(code)) && code !== '' && code !== null
  ? { kind: 'command-finished', detail: { exit: Number(code) === 0 ? 'ok' : 'failed' } } : null);

export function tabCounts(wins) {
  const out = {};
  for (const [wid, w] of Object.entries(wins && typeof wins === 'object' ? wins : {})) out[wid] = Array.isArray(w?.tabs) ? w.tabs.length : 0;
  return out;
}
export function tabEvents(prev, now) {
  const out = [];
  const a = prev || {}, b = now || {};
  for (const wid of new Set([...Object.keys(a), ...Object.keys(b)])) {
    const was = a[wid] || 0, is = b[wid] || 0;
    if (is > was) out.push({ kind: 'tab-opened', detail: { tabs: cap(is, 99) } });
    else if (is < was) out.push({ kind: 'tab-closed', detail: { tabs: cap(is, 99) } });
  }
  return out;
}
