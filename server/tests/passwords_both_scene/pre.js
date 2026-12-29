// pre.js — goes before the theme bundle in tests/app_scene_headless.sh passwords_both_scene (a test tool, never shipped): one made-up vault, a made-up security
// key and lord-server's secret fields as counts with no text. No lord-vault, no key of the computer's, nothing of the person's.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; if (typeof real !== 'function') return; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  const setProp = lord.setProp; lord.setProp = (id, k, v) => (k === 'protected' ? undefined : setProp(id, k, v));      // the pictures show it as the person sees it
  const fields = new Map();
  let next = 1, keys = 0;
  const tell = (h, what) => globalThis.__lordSecret(h, what, fields.get(h) || 0);
  lord.secret = {
    add: () => { fields.set(next, 0); return next++; }, open: () => 0,
    focus: (h) => { keys = h && fields.has(h) ? h : 0; return !h || fields.has(h); },
    close: (h) => { if (keys === h) keys = 0; return fields.delete(h); },
    chars: (h) => fields.get(h) || 0, same: (a, b) => a !== b && fields.has(a) && fields.has(b) && fields.get(a) === fields.get(b),
    check: (h, rule) => (rule === 'strength' && fields.get(h) ? { score: Math.min(4, Math.floor(fields.get(h) / 4)), bits: fields.get(h) * 5, common: false } : null),
    paste: () => false, caps: () => false, usable: () => !globalThis.SCENE_NO_KEYBOARD,
  };
  const type = (n) => { if (!keys) return false; for (let i = 0; i < n; i++) { fields.set(keys, fields.get(keys) + 1); tell(keys, 'change'); } return true; };
  globalThis.__appScene = { texts, parent, type, word: (what) => { const h = keys; if (h) tell(h, what); return !!h; } };
  if (lord.disks) lord.disks.list = () => [];
  lord.fs.mounts = lord.fs.volumes = () => [];
  if (lord.apps) lord.apps.launchPackage = () => false;
  const now = Math.floor(Date.now() / 1000), DAY = 86400, code = '0AB1C-2DE3F-4GH5J-6KM7N-8PQ9R-0ST1V-2WX3Y-4ZA5B';
  const E = (i, title, sub, cat) => ({ id: String(i).padStart(32, '0'), title, sub, cat, modified: now, created: now, url: '' });
  const items = [E(1, 'Demo Bank', 'ana', 'finance'), E(2, 'Ana’s mail', 'ana@example.test', 'email'), E(3, 'Demo Shop', 'ana@example.test', 'internet')];
  const key = (id, type, label, pin, days) => ({ id, type, label, pin, created: now - days * DAY });
  const V = globalThis.__fakeVault = {
    reqs: [], exists: true, open: false, both: false, main: {}, key: null, slow: 0, lockFails: '', lockSlow: 0, kept: 'yes', errors: {}, code,
    slots: { one: [{ id: '0000006d61696e00', type: 'password', created: now - 90 * DAY, main: true }, key('aa', 'fido', 'Demo key', true, 60), { id: 'cc', type: 'recovery', created: now - 90 * DAY }],
      both: [{ id: '0000006d61696e00', type: 'recovery', created: now - 12 * DAY, main: true }, key('aa', 'both', 'Demo key', true, 12), key('ab', 'both', 'Spare', true, 12)] },
  };
  const out = [];
  let id = 0;
  const event = (e) => out.push({ id: 0, kind: 'evt', data: e });
  V.plug = (k) => { V.key = k; out.push({ id: 0, kind: 'key' }); };
  const status = () => ({ ok: true, main: { exists: V.exists, unlocked: V.open, count: items.length, autolock: 300, places: true, format: 'kdbx', mainKey: V.both ? 'recovery' : 'password', both: V.both || undefined, kdf: { alg: 'argon2', mib: 64, passes: 9 },
    slots: V.exists ? V.slots[V.both ? 'both' : 'one'].filter((s) => !(V.gone || []).includes(s.id)).map((s) => (s.type === 'both' && !(V.odd || []).includes(s.id) ? { ...s, stays: true } : s)) : [], place: { ok: true, state: 'ok', kind: 'kdbx', name: 'Passwords.kdbx', folder: '~/Passwords' }, ...V.main }, login: { exists: true, unlocked: true, slots: [] } });
  // → [answer, does it need a touch]
  const answer = (op, q) => {
    if (V.errors[op]) { const e = V.errors[op]; delete V.errors[op]; return [{ ok: false, error: e }]; }
    if (op === 'status') return [status()];
    if (op === 'key-state') return [V.key ? { ok: true, pin: V.key.pin, tries: V.key.tries ?? 8, min: 4, always: false, ...(V.key.noPin ? { canPin: false } : null), ...(q.whose && V.open && !V.key.mute ? { mine: V.key.rows || [] } : null) } : { ok: false, error: 'fido-no-device' }];
    if (op === 'key-pin') { V.key = { ...V.key, pin: true }; return [{ ok: true }]; }
    if (op === 'unlock') {
      if (V.main.less && q.anyway !== V.main.lessMark) return [{ ok: false, error: 'asks-less' }];
      if (V.main.less) V.main = { readOnly: 'ways' };
      if (V.main.otherBoth && q.method !== 'both' && q.method !== 'recovery') return [{ ok: false, error: 'bad-key' }];      // a file that needs both opens with nothing less
      V.open = true;
      return [{ ok: true }, q.method === 'both' || q.method === 'fido'];
    }
    if (op === 'create') { V.exists = V.open = true; V.both = q.method === 'both'; return [{ ok: true, recovery: code }, V.both || q.method === 'fido', V.both || q.method === 'fido']; }
    if (op === 'slot-add' && q.new && V.reqs.filter((x) => x.op === 'prepare').pop()?.both !== true) return [{ ok: false, error: 'fido-no-credential' }];      // it is made only for a change prepared for both; else it looks for one of its keys
    if (op === 'slot-add') return [{ ok: true, slot: q.new ? 'dd' : V.touches || 'aa' }, q.method === 'fido', !!q.new];
    if ((op === 'password-change' || op === 'recovery-new') && q.out) V.gone = q.out.split(',');
    if (op === 'password-change' || op === 'recovery-new') return [{ ok: true, recovery: code }];
    if (op === 'ways-mine') { if (q.mine === false && V.main.readOnly && V.theirs) return [{ ok: false, error: 'read-only' }]; V.main = {}; V.open = false; return [{ ok: true }]; }
    if (op === 'lock') { if (V.lockFails) return [{ ok: false, error: V.lockFails }]; V.open = false; return [{ ok: true }, false, false, V.lockSlow]; }
    if (op === 'list') return [{ ok: true, meta: { kdbxOffer: 1 }, cats: [], tags: [], entries: q.v === 'login' ? [] : items }];
    if (op === 'get') return [{ ok: true, entry: { ...items.find((e) => e.id === q.id), f: [], tags: [], att: [], hist: [] } }];
    return [op === 'report' ? { ok: true, weak: [], reused: [], old: [] } : op === 'strength' ? { ok: true, score: 4, bits: 90 } : { ok: true }];
  };
  const request = (q) => {
    const n = ++id, [d, touch, make, late] = answer(q.op, q);
    V.reqs.push(q);
    const say = () => out.push({ id: n, kind: 'rep', data: d });
    if (!touch) { if (late) setTimeout(say, late); else say(); return n; }
    event({ ev: 'touch' });
    if (make) { setTimeout(() => event({ ev: 'touch', again: true }), V.slow); setTimeout(() => { event({ ev: 'key-pin-kept', kept: V.kept }); say(); }, V.slow * 2 + 50); } else setTimeout(say, V.slow + 50);
    return n;
  };
  const OPS = { 'vault.unlock': 'unlock', 'vault.create': 'create', 'vault.password-change': 'password-change', 'vault.slot-add': 'slot-add', 'vault.key-pin': 'key-pin' };
  let token = 40;
  const place = (kind, a, b) => ({ token: ++token, folder: '~/Passwords', name: (kind === 'suggested' ? b : a) || 'Passwords.kdbx', removable: false, fat: false });
  const vault = { appMode: true, place, available: () => true, request: (j) => request(JSON.parse(j)),
    vaults: (verb) => (verb === 'list' ? { max: 16, save: 0, vaults: [{ no: 0, title: '', color: '', icon: '', typed: false, used: now, kind: 'kdbx', state: 'ok', disk: '', removable: false, file: 'Passwords.kdbx', folder: '~/Passwords', open: V.open }] } : { ok: true, no: 0 }),
    requestSecret: (verb, list, j) => { const f = Object.fromEntries(list.split(',').map((x) => x.split('=')).map(([k, h]) => [k, Number(h)])), q = { op: OPS[verb], ...JSON.parse(j), secrets: Object.fromEntries(Object.entries(f).map(([k, h]) => [k, fields.get(h) || 0])) }; for (const h of Object.values(f)) lord.secret.close(h); return request(q); },
    keyState: () => (V.noUsb ? { error: 'fido-denied' } : V.key ? { keys: V.key.keys || 1, name: V.key.name || 'YubiKey 5C NFC' } : { keys: 0 }),
    poll: () => (out.length ? JSON.stringify(out.splice(0)) : null), pending: () => out.length, lock: () => {}, fidoDevices: () => (V.key ? [{ id: 1, name: 'YubiKey 5C NFC' }] : []), fidoAttach: () => ({ ok: true, name: 'YubiKey 5C NFC' }), promptDone: () => {} };
  try { Object.defineProperty(lord, 'vault', { value: vault, configurable: true, writable: true }); } catch (e) { lord.vault = vault; }
})();
