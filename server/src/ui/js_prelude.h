/* js_prelude.h — the JS polyfills evaluated before any bundle (console, timers, animation frames).
 * Only ui/js.c includes it, and tests/timer_order_test.c, which checks the timers against the
 * algorithm of 0.8.6's first build (the same callbacks in the same order, the same waits).
 *
 * The real event loop is lord-server's (main.c): it calls __lordTick(now) and sleeps for what it
 * returns (ms until the next timer, -1 with none). Due timers run by their deadline, then by id
 * (the order they were set), each at most once per tick; one set while the tick runs waits for the
 * next tick, as does one cleared before its turn. minAt is the earliest deadline, so a tick with
 * nothing due returns without looking at the timers: it is exact except after clearing the
 * earliest one (stale), and then it is computed again before it is used.
 *
 * Each timer and animation frame keeps the origin of the run that set it (lord.__origin, js.c; hands.h
 * HANDS_ORIGIN_*) and its callback runs as it (lord.__originSet): an interval the desktop set at its start is the
 * shell's own even right after an AI agent's click, a timer the agent's click set is the agent's. Both natives are
 * taken here and deleted from lord before any bundle runs (absent in a test's fake lord: nothing is set then). */
#ifndef LORD_JS_PRELUDE_H
#define LORD_JS_PRELUDE_H

static const char prelude[] =
    "(function(){\n"
    "const g = globalThis;\n"
    /* never nothing: undefined, a function, and QuickJS's "no value" (typeof 'unknown': a native call that returned an
     * exception without throwing one) used to print as an empty string (the 2026-12-06 "react (error): " line) */
    "const fmt = v => typeof v === 'string' ? v : v instanceof Error ? ((v.message || v.name || 'Error') + '\\n' + (v.stack || '')) :\n"
    "  (() => { try { const s = JSON.stringify(v); if (s !== undefined) return s; } catch (e) {}\n"
    "    const t = typeof v; if (t === 'undefined') return 'undefined'; if (t === 'function') return '<function ' + (v.name || '') + '>';\n"
    "    try { return t === 'symbol' || t === 'object' ? String(v) : '<' + t + '>'; } catch (e) { return '<' + t + '>'; } })();\n"
    "const out = p => (...a) => lord.log(p + a.map(fmt).join(' '));\n"
    "g.console = { log: out(''), info: out(''), debug: out(''), warn: out('[warn] '), error: out('[error] ') };\n"
    "g.performance = { now: () => lord.now() };\n"
    "const originOf = typeof lord.__origin === 'function' ? lord.__origin : () => 1;\n"
    "const runAs = typeof lord.__originSet === 'function' ? lord.__originSet : () => {};\n"
    "try { delete lord.__origin; delete lord.__originSet; } catch (e) {}\n"
    "let nextId = 1; const timers = new Map();\n"
    "let minAt = Infinity, stale = false;\n"
    "const add = (fn, ms, args, repeat) => { const id = nextId++; ms = Math.max(0, +ms || 0);\n"
    "  const at = lord.now() + ms; timers.set(id, { id, fn, args, at, ms, repeat, o: originOf() });\n"
    "  if (at < minAt) minAt = at; return id; };\n"
    "g.setTimeout = (fn, ms, ...a) => add(fn, ms, a, false);\n"
    "g.setInterval = (fn, ms, ...a) => add(fn, ms, a, true);\n"
    "g.setImmediate = (fn, ...a) => add(fn, 0, a, false);\n"
    "g.clearTimeout = g.clearInterval = g.clearImmediate = id => {\n"
    "  const t = timers.get(id); if (t === undefined) return;\n"
    "  timers.delete(id); if (t.at <= minAt) stale = true; };\n"
    "const lowest = () => { let m = Infinity; for (const t of timers.values()) if (t.at < m) m = t.at; minAt = m; stale = false; };\n"
    "g.queueMicrotask = fn => { Promise.resolve().then(fn); };\n"
    "let frames = new Map(), frameId = 1, left = null;\n"
    "g.requestAnimationFrame = fn => { const id = frameId++; frames.set(id, { fn, o: originOf() }); return id; };\n"
    "g.cancelAnimationFrame = id => { frames.delete(id); if (left !== null) left.delete(id); };\n"
    "g.__lordTick = now => {\n"
    "  if (stale) lowest();\n"
    "  if (now >= minAt) {\n"
    /* minAt is worked out again once they ran (stale): a task the watchdog stops in one of them (QuickJS's
     * uncatchable "interrupted", js.c on_interrupt) skips every catch and the rest of this function, and the due
     * ones after it must still be due at the next tick. A minAt taken before they ran left them out: after a stall
     * every timer is due, and the next ticks returned Infinity and never ran one again (2026-12-06, frozen clock) */
    "    const due = [];\n"
    "    for (const t of timers.values()) if (t.at <= now) due.push(t);\n"
    "    due.sort((a, b) => a.at - b.at || a.id - b.id);\n"
    "    stale = true;\n"
    "    for (const t of due) {\n"
    "      if (!timers.has(t.id)) continue;\n"
    "      if (t.repeat) { t.at = now + Math.max(t.ms, 1); if (t.at < minAt) minAt = t.at; } else timers.delete(t.id);\n"
    "      runAs(t.o);\n"
    "      try { t.fn(...t.args); } catch (e) { console.error('timer:', e); }\n"
    "    }\n"
    "  }\n"
    "  if (stale) lowest();\n"
    "  const n = lord.now(); return timers.size ? Math.max(0, minAt - n) : -1;\n"
    "};\n"
    /* left: the frame callbacks of a run the watchdog stopped that never had their turn (each one leaves the batch as
     * it starts): they go first in the next frame, which is asked for */
    "g.__lordWantsFrame = () => frames.size > 0 || (left !== null && left.size > 0);\n"
    "g.__lordFrame = now => { let f = frames; frames = new Map();\n"
    "  if (left !== null) { for (const [id, x] of f) left.set(id, x); f = left; }\n"
    "  left = f;\n"
    "  for (const [id, x] of f) { f.delete(id); runAs(x.o); try { x.fn(now); } catch (e) { console.error('raf:', e); } }\n"
    "  left = null; };\n"
    "})();\n";

#endif
