// rootguard.js — what the runtime does when the theme's own tree throws (runtime/index.js render, ShellGuard).
//
// React 19 unmounts the whole root on an error no boundary catches: every node of the desktop goes, lord-server's
// loop and the apps keep running, and the screen stays black until the session is restarted (2026-12-06: GNOME Web
// QA with Hands, the maintainer had to reset the computer). Apps already stop at their own window (sdk/components.jsx
// AppBoundary); this is the boundary above the whole shell. A LordOS theme is mounted again (the windows, settings
// and the rest live in stores outside React, so the desktop comes back as it was; what only a component held, such
// as an unsaved text in an app's state, is lost, as it was with the black screen), and every failure is logged with
// what was thrown and React's component stack, so the cause can be found. A community theme is taken off instead
// (sdk/themeapi.js, lord.themes.fail), as before.
//
// Pure: no React and no lord here (tests/root_guard_test.mjs).

// How long the shell waits before it is mounted again after its n-th failure in a row (1, 2, 3, then every 30 s):
// one bad render comes back at once, a tree that throws every time costs a render every 30 s, never a loop.
export const ROOT_RETRY_MS = [50, 1000, 5000, 30000];
// mounted this long without failing: the next failure counts as the first again
export const ROOT_STABLE_MS = 60000;

export function retryDelay(failures) {
  const i = Math.max(1, failures | 0) - 1;
  return ROOT_RETRY_MS[Math.min(i, ROOT_RETRY_MS.length - 1)];
}

// failures in a row, given the previous count and when the tree was last mounted
export function nextFailures(prev, mountedAt, now) {
  if (!prev || !(now - mountedAt < ROOT_STABLE_MS)) return 1;
  return prev + 1;
}

// A thrown value in words, never empty. The log of 2026-12-06 read "react (error): " and nothing else: the value was
// either undefined or QuickJS's "no value" (a native lord.* function that returned an exception without throwing
// one: typeof is 'unknown' there, and JSON.stringify gives undefined).
export function describeThrown(e) {
  const t = typeof e;
  if (t === 'undefined') return 'undefined was thrown (no error object)';
  if (t !== 'object' && t !== 'string' && t !== 'number' && t !== 'boolean' && t !== 'function' && t !== 'symbol' && t !== 'bigint')
    return `a value of type ${t} was thrown: a native lord.* call failed without an exception (a lord-server bug)`;
  if (e === null) return 'null was thrown';
  if (t === 'string') return e ? `"${e.slice(0, 300)}" was thrown (a string)` : 'an empty string was thrown';
  if (t !== 'object') { try { return `${String(e)} was thrown (a ${t})`; } catch (x) { return `a ${t} was thrown`; } }
  let msg = '', name = '', stack = '';
  try { msg = typeof e.message === 'string' ? e.message : ''; name = typeof e.name === 'string' ? e.name : ''; } catch (x) { /* a getter that throws */ }
  try { stack = typeof e.stack === 'string' ? e.stack.trim() : ''; } catch (x) { /* same */ }
  if (msg || name) return `${name || 'Error'}: ${msg || '(no message)'}${stack ? `\n${stack}` : ''}`;
  try { const s = JSON.stringify(e); if (s !== undefined) return s.slice(0, 300); } catch (x) { /* a cycle */ }
  try { return String(e).slice(0, 300); } catch (x) { return 'an object without a message was thrown'; }
}

// The component stack React gives (errorInfo.componentStack), cut to its first lines: in a minified bundle each one
// reads "at xY (theme.bundle.js:L:C)", the position the theme's source map turns into a component.
export function shortStack(info, lines = 12) {
  let s = '';
  try { s = typeof info?.componentStack === 'string' ? info.componentStack : ''; } catch (x) { s = ''; }
  return s.split('\n').map((l) => l.trim()).filter(Boolean).slice(0, lines).map((l) => `    ${l}`).join('\n');
}
