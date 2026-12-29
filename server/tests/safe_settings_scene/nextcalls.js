// nextcalls.js — a test tool, never shipped: over the safes' stand-in (../safes_scene/standin.js, which encrypts nothing), the optional calls of sdk/safenative.js — one
// guided change, a way that needs both, trying, keeping, checking, a new safe, a key's PIN — with the answers and errors the contract says. Its ways have an id of
// their own that doesn't move, and its security keys are things: which one is plugged in, and whether it has a PIN.
//
// __safeStandin.next: { ways(path), set(path, ways), keys, plugged, minutes, fail(call, code), at: the change going on, deaf: a cancel comes too late }. tells: a key says which ways are its own (keyState's mine). A way here: { id, kind, label, len, dev, pin, added… }
import { canRemove, closingOf, PASSWORD_MIN, waysOf } from '../../../sdk/safemodel.js';

export function withNextCalls(safe, control, inner) {
  const { need, run, key, recovery, stop, chars, send, later, open, k, half } = inner;
  let n = 0, turn = 0;
  const next = { keys: { 'YubiKey 5C NFC': { pin: 0, tries: 8 } }, asks: 0, tells: true, until: 300000, at: null, vault: false, cut: {} };
  // which keys are plugged in: a name, a list, or null. The one that is touched is the last; and the desktop is told, as lord-server does
  let here = ['YubiKey 5C NFC'];
  Object.defineProperty(next, 'plugged', { get: () => here[here.length - 1] || '', set: (v) => { here = [].concat(v || []); globalThis.__lordSafe?.(0, 'keys', '{}'); } });
  const fails = {};
  next.fail = (call, code) => { fails[call] = code; };
  const say = (call) => { const c = fails[call]; if (c) { delete fails[call]; stop(c); } };
  const id = (kind) => `${kind[0]}${n++}x`;
  // a key with no name of its own gets its model's, or "… (2)" when it is taken, as lord-server does
  const free = (s, model) => { let l = model; for (let i = 2; list(s).some((w) => w.label === l); i++) l = `${model} (${i})`; return l; };
  const list = (s) => {
    if (!s.ways) s.ways = [...s.passwords.map((len) => ({ id: id('password'), kind: 'password', label: '', len, added: s.at })), ...s.keys.map((dev) => ({ id: id('key'), kind: 'key', label: dev, dev, pin: false, added: s.at })), { id: 'r', kind: 'recovery', label: '', added: s.at }];
    return s.ways;
  };
  next.ways = (path) => list(need(path));
  next.set = (path, ways) => { need(path).ways = ways.map((w) => ({ id: id(w.kind), label: '', added: Date.now(), ...w })); };
  next.mark = (path, x) => Object.assign(need(path), x);
  const seen = (s) => list(s).map(({ len, dev, ...w }) => ({ ...w, ...(dev && !w.pin && next.keys[dev]?.pin && w.known ? { hasPin: true } : null) })).map(({ known, ...w }) => w);
  const f = (fields, name, proof) => fields[proof ? `proof${name[0].toUpperCase()}${name.slice(1)}` : name];
  // what is read of the fields while they are there: how many characters each has
  const read = (fields, proof) => ({ password: chars(f(fields, 'password', proof)), recovery: chars(f(fields, 'recovery', proof)), pin: chars(f(fields, 'pin', proof)) });
  // which ways that opens: throws the contract's code
  const opens = (s, way, got, without = []) => {
    const all = list(s).filter((w) => !without.includes(w.id));
    if (way === 'recovery') { if (![47, 40].includes(got.recovery)) stop('wrong'); return all.find((w) => w.kind === 'recovery'); }
    if (way === 'password') { const w = all.find((x) => x.kind === 'password' && x.len === got.password); if (!w) stop('wrong'); return w; }
    const dev = next.keys[next.plugged];
    const mine = all.filter((w) => w.kind === way && w.dev === next.plugged);
    if (!mine.length) stop('other-key');
    const w = mine.find((x) => way === 'key' || x.len === got.password);
    if (!w) stop('wrong');
    if (w.pin) { if (!got.pin) stop('pin-needed'); if (got.pin !== dev.pin) { k.tries = --dev.tries; stop(next.replug ? 'pin-replug' : 'pin'); } dev.tries = 8; }
    w.known = true;
    return w;
  };
  const touch = (way, c, then) => (way === 'key' || way === 'both' ? key(c, then) : then());
  const late = (c, fn) => { try { fn(); } catch (e) { c.fail(e.code || 'failed'); } };
  const used = (w) => { if (w) w.used = Date.now(); return w; };
  const change = (path, ch) => { const a = next.at; if (!a || a.path !== path || a.change !== ch || Date.now() > a.until) { next.at = null; stop('change-gone'); } return a; };
  const newPassword = (fields) => { const len = chars(fields.password); if (len < PASSWORD_MIN) stop('short'); if (!inner.secret().same(fields.password, fields.repeat)) stop('mismatch'); return len; };

  // ---- today's, over ways with an id ----
  safe.info = (path) => run(null, () => { say('info'); if (!need(path)) stop(inner.files.exists(path) ? 'not-safe' : 'missing'); }, (c) => { const s = need(path); if (!s) { c.fail('missing'); return; } c.done({ uuid: s.uuid, size: s.size, used: s.used, kept: s.kept, closing: { key: 'ask', ...s.closing }, ways: seen(s), opened: s.opened || '', ...(s.neededBoth ? { neededBoth: true } : null), recoveryChecked: s.recoveryChecked || 0, checked: s.checked || 0 }); });
  safe.setClosing = (path, json) => { const s = need(path); if (!s) return false; s.closing = closingOf(JSON.parse(json)); return true; };
  // the key that opened them is taken out (or put back). apart: the 2 s are over already. ms: how long they wait for an answer
  const out = new Map();                              // path → the timer that closes it
  const shut = (path) => { out.delete(path); const by = k.busy[path]; globalThis.__lordSafe(0, by?.length ? 'left' : 'closed', JSON.stringify({ path, why: 'key', ...(by?.length ? { by } : null) })); if (!by?.length) open.delete(path); };
  next.keyOut = (paths, ms = 30000) => {
    const ask = paths.filter((p) => open.has(p) && (need(p).closing?.key || 'ask') === 'ask');
    for (const p of paths) if (open.has(p) && need(p).closing?.key === 'close') shut(p);
    for (const p of ask) { const me = {}; out.set(p, me); setTimeout(() => { if (out.get(p) === me) shut(p); }, ms); }
    if (ask.length) globalThis.__lordSafe(0, 'keyout', JSON.stringify({ paths: ask, left: ms }));
  };
  next.keyBack = () => { const paths = [...out.keys()]; out.clear(); globalThis.__lordSafe(0, 'keyback', JSON.stringify({ paths })); };
  safe.keepOpen = (path) => out.delete(path);
  const plainClose = safe.close;
  safe.close = (path) => { out.delete(path); return plainClose(path); };
  const plainOpen = safe.open;
  safe.open = (path, json, fields) => {
    const { way } = JSON.parse(json), s = need(path);
    if (!s || open.has(path) || way === 'passwords') return plainOpen(path, json, fields);
    let got;
    return run(fields, () => { got = read(fields); if (way === 'password' || way === 'recovery') opens(s, way, got); },
      (c) => touch(way, c, () => late(c, () => { const w = used(opens(s, way, got)); s.opened = w.id; s.checked = Date.now(); c.done(half({ mount: inner.enter(path) })); })));
  };
  safe.addWay = (path, json, fields) => {
    const a = JSON.parse(json), s = need(path);
    let got, len = 0, pin = 0;
    return run(fields, () => { say('addWay'); got = read(fields, true); pin = chars(fields.pin); if (a.kind === 'password') len = newPassword(fields); if (a.proof === 'password' || a.proof === 'recovery') opens(s, a.proof, got); },
      (c) => touch(a.proof, c, () => late(c, () => {
        used(opens(s, a.proof, got));
        const add = () => { list(s).push({ id: id(a.kind), kind: a.kind, label: a.label || (a.kind === 'key' ? free(s, next.plugged) : ''), added: Date.now(), ...(a.kind === 'key' ? { dev: next.plugged, pin: pin > 0 } : { len }) }); c.done(half({ ways: seen(s) })); };
        if (a.kind === 'key') key(c, add); else add();
      })));
  };
  safe.removeWay = (path, json, fields) => {
    const a = JSON.parse(json), s = need(path);
    let got;
    return run(fields, () => { got = read(fields, true); if (!canRemove(waysOf(seen(s)), a.id)) stop('last-way'); if (a.proof === 'password' || a.proof === 'recovery') opens(s, a.proof, got, [a.id]); },
      (c) => touch(a.proof, c, () => late(c, () => { used(opens(s, a.proof, got, [a.id])); s.ways = list(s).filter((w) => w.id !== a.id); c.done(half({ ways: seen(s) })); })));
  };
  safe.newRecovery = (path, json, fields) => {
    const a = JSON.parse(json), s = need(path);
    let got;
    return run(fields, () => { got = read(fields, true); if (a.proof === 'password' || a.proof === 'recovery') opens(s, a.proof, got); },
      (c) => touch(a.proof, c, () => late(c, () => { opens(s, a.proof, got); Object.assign(list(s).find((w) => w.kind === 'recovery'), { added: Date.now() }); s.recoveryChecked = 0; c.done(half({ recovery: recovery() })); })));
  };

  // ---- one guided change ----
  safe.begin = (path, json, fields) => {
    const a = JSON.parse(json), s = need(path);
    let got;
    return run(fields, () => { say('begin'); got = read(fields, true); if (a.proof === 'password' || a.proof === 'recovery') opens(s, a.proof, got); },
      (c) => touch(a.proof, c, () => late(c, () => {
        const by = used(opens(s, a.proof, got)), all = list(s), of = (kind) => all.filter((w) => w.kind === kind), ids = (l) => l.map((w) => w.id);
        const keys = of('key'), both = of('both');
        // which go, and which keys have to be there for what is new
        const joined = (w, l) => l.some((x) => x.dev === w.dev);
        const [goes, bring] = {
          both: [[...of('password'), ...keys], keys.filter((w) => !joined(w, both))], password: [[...keys, ...both], []], key: [[...of('password'), ...both], both.filter((w) => !joined(w, keys))],
          either: [both, both.filter((w) => !joined(w, keys))], newpassword: [both.length ? both : all.filter((w) => w.kind === 'password' && (!a.id || w.id === a.id)), []], pin: [all.filter((w) => w.id === a.id), []],
        }[a.goal];
        next.at = { path, change: `c${++turn}`, goal: a.goal, goes: ids(goes), bring: ids(bring), made: [], until: Date.now() + next.until, len: a.proof === 'password' || a.proof === 'both' ? got.password : 0, by, before: next.cut[path] || [] };
        delete next.cut[path];
        const { change: ch, until, before } = next.at;
        c.done({ change: ch, ways: seen(s), goes: ids(goes), bring: ids(bring), before, until });
      })));
  };
  safe.step = (path, json, fields) => {
    const a = JSON.parse(json), s = need(path);
    let at, len = 0, pin = 0;
    return run(fields, () => {
      say('step'); at = change(path, a.change); pin = chars(fields.pin);
      if (a.kind === 'password' || (a.kind === 'both' && fields.password)) len = newPassword(fields);
      if (a.kind === 'both' && !len) { len = at.len; if (!len) stop('short'); }
    }, (c) => touch(a.kind, c, () => late(c, () => {
      const all = list(s), dev = next.keys[next.plugged], made = [];
      if (a.kind === 'recovery') { at.code = recovery(); all.push({ id: 'r2', kind: 'recovery', label: '', added: Date.now() }); at.goes.push('r'); made.push('r2'); }
      else if (a.kind === 'password') { all.push({ id: id('password'), kind: 'password', label: '', len, added: Date.now() }); made.push(all[all.length - 1].id); }
      else {
        if (pin && !dev.pin) stop('no-pin-set');
        if (pin && pin !== dev.pin) { k.tries = --dev.tries; stop(next.replug ? 'pin-replug' : 'pin'); }
        const both = at.goal === 'newpassword', old = all.find((w) => (at.goal === 'pin' ? at.goes.includes(w.id) : at.bring.includes(w.id)) && w.dev === next.plugged);
        if (at.made.some((i) => all.find((w) => w.id === i)?.dev === next.plugged)) stop('same-key');
        if (!old && a.label == null && !both) stop('other-key');
        // a new password: every key again, by its public half
        for (const w of both ? all.filter((x) => at.goes.includes(x.id)) : [old || { dev: next.plugged, label: a.label || free(s, next.plugged) }]) { all.push({ id: id(a.kind), kind: a.kind, label: w.label, dev: w.dev, pin: both ? w.pin : pin > 0, added: Date.now(), ...(a.kind === 'both' ? { len } : null) }); made.push(all[all.length - 1].id); }
        if (old) at.bring = at.bring.filter((i) => i !== old.id);
      }
      if (len) at.len = len;
      at.made.push(...made);
      c.done({ ways: seen(s), made, bring: at.bring, ...(at.code && a.kind === 'recovery' ? { recovery: at.code } : null), ...((a.kind === 'key' || a.kind === 'both') && !dev.pin ? { noPin: true } : null) });
    })));
  };
  safe.finish = (path, json, fields) => {
    const a = JSON.parse(json), s = need(path);
    let at, got;
    return run(fields, () => { say('finish'); at = change(path, a.change); got = read(fields, true); if (at.code && !at.noted) stop('unnoted'); if (at.bring.some((i) => !(a.drop || []).includes(i))) stop('bring-key'); if (a.proof === 'password' || a.proof === 'recovery') opens(s, a.proof, got, at.goes); },
      (c) => touch(a.proof, c, () => late(c, () => {
        used(opens(s, a.proof, got, at.goes));
        s.ways = list(s).filter((w) => !at.goes.includes(w.id)); next.at = null;
        if (!s.ways.some((w) => w.kind === 'recovery')) stop('no-recovery');
        c.done({ ways: seen(s), ...(a.keep ? { kept: next.vault ? 'old' : true } : null) });
      })));
  };
  safe.undo = (path, json) => run(null, () => { say('undo'); const a = change(path, JSON.parse(json).change); if (a.before.includes(a.by?.id)) stop('other-way'); }, (c) => { const s = need(path), a = next.at; s.ways = list(s).filter((w) => !a.made.includes(w.id) && !a.before.includes(w.id)); next.at = null; c.done({ ways: seen(s), recovery: a.code ? 'before' : 'same' }); });
  const cancel = safe.cancel;
  // (deaf: a cancel that comes too late, as when the answer was on its way)
  safe.cancel = (i) => { if (next.deaf) return false; if (next.at?.code) next.at.noted = true; return cancel(i); };

  // ---- the smaller ones ----
  safe.rename = (path, json) => { const a = JSON.parse(json), w = list(need(path)).find((x) => x.id === a.id); if (!w) return false; w.label = a.label; return true; };
  safe.tryWay = (path, json, fields) => { const { way } = JSON.parse(json), s = need(path); let got; return run(fields, () => { got = read(fields); if (way === 'password' || way === 'recovery') opens(s, way, got); }, (c) => touch(way, c, () => late(c, () => { const w = opens(s, way, got); if (way === 'recovery') s.recoveryChecked = Date.now(); c.done({ way: w.id }); }))); };
  safe.keep = (path, json, fields) => { const { way } = JSON.parse(json), s = need(path); let got; return run(fields, () => { if (next.vault) stop('vault-locked'); got = read(fields); if (way === 'password') opens(s, way, got); }, (c) => touch(way, c, () => late(c, () => { opens(s, way, got); s.kept = true; c.done({ kept: true }); }))); };
  safe.forget = (path) => run(null, () => { if (next.vault) stop('vault-locked'); }, (c) => { need(path).kept = false; c.done({ kept: false }); });
  safe.check = (path, json, fields) => { const { way } = JSON.parse(json), s = need(path); let got; return run(fields, () => { if (open.has(path)) stop('in-use'); got = read(fields); if (way === 'password' || way === 'recovery') opens(s, way, got); }, (c) => touch(way, c, () => late(c, () => { opens(s, way, got); const ok = !(k.damaged || []).includes(path); if (ok) s.checked = Date.now(); c.done({ ok, header: next.header || 'both' }); }))); };
  safe.keyState = (path) => { next.asks++; return run(null, () => say('keyState'), (c) => { const d = next.keys[next.plugged]; c.done(here.length !== 1 ? { keys: here.length } : { keys: 1, name: next.plugged, pin: d.pin > 0, tries: d.tries, min: 4, always: !!d.always, ...(next.tells && path ? { mine: list(need(path)).filter((w) => w.dev === next.plugged).map((w) => w.id) } : null) }); }); };
  safe.keyPin = (json, fields) => { let old, pin; return run(fields, () => { const d = next.keys[next.plugged]; old = chars(fields.pin); pin = chars(fields.newPin); if (d.pin && !old) stop('pin-needed'); if (pin < 4) stop('pin-short'); if (d.pin && old !== d.pin) { k.tries = --d.tries; stop('pin'); } if (!inner.secret().same(fields.newPin, fields.repeat)) stop('mismatch'); }, (c) => { const d = next.keys[next.plugged]; d.pin = pin; d.tries = 8; c.done({ tries: 8 }); }); };
  safe.renew = (path, json, fields) => {
    const a = JSON.parse(json), s = need(path);
    let got, len = 0, pin = 0;
    return run(fields, () => { if (open.has(path)) stop('in-use'); if (inner.files.exists(a.to)) stop('exists'); got = read(fields); pin = chars(fields.newPin); if (a.password || a.both) len = chars(fields.newPassword); if (a.way === 'password' || a.way === 'recovery') opens(s, a.way, got); },
      (c) => touch(a.way, c, () => late(c, () => {
        opens(s, a.way, got);
        const made = () => { inner.files.write(a.to, 'LordOS safe stand-in: nothing in it is encrypted\n'); inner.made.set(a.to, { ...s, uuid: '', kept: !!a.keep, at: Date.now(), recoveryChecked: 0, ways: [{ id: 'n', kind: a.both ? 'both' : a.key ? 'key' : 'password', label: a.password ? '' : next.plugged, len, added: Date.now(), ...(a.password ? null : { dev: next.plugged, pin: pin > 0 }) }, { id: 'r', kind: 'recovery', label: '', added: Date.now() }] }); c.done({ path: a.to, recovery: recovery(), files: 1221 }); };
        const at = (part, i) => { if (c.job.over) return; if (i > 5) { if (part === 'copy') at('compare', 0); else made(); return; } send(c.id, 'progress', { part, done: Math.round(s.used * i / 5), total: s.used }); later(k.shrinkMs ?? 60, () => at(part, i + 1)); };
        if (a.key || a.both) key(c, () => at('copy', 0)); else at('copy', 0);
      })));
  };
  control.next = next;
}
