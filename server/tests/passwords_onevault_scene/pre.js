// pre.js — goes before the theme bundle in tests/app_scene_headless.sh passwords_onevault_scene (a test tool, never shipped): several
// made-up vaults (no lord-vault, nothing of the person's), and which text each node shows.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; if (typeof real !== 'function') return; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  globalThis.__appScene = { texts, parent };
  // the pictures show the fields as the person sees them (in a real capture they are covered)
  const setProp = lord.setProp; lord.setProp = (id, k, v) => (k === 'protected' ? undefined : setProp(id, k, v));
  if (lord.disks) lord.disks.list = () => [];      // no disk of this computer
  lord.fs.mounts = lord.fs.volumes = () => [];
  if (lord.apps) lord.apps.launchPackage = () => false;      // Passwords in this process, over the made-up vaults
  const now = Math.floor(Date.now() / 1000), DAY = 86400;
  const E = (i, title, sub, cat, extra) => ({ id: String(i).padStart(32, '0'), title, sub, cat, modified: now, created: now, url: ['internet', 'email'].includes(cat) ? `https://${title.split(' ')[0].toLowerCase()}.example` : '', ...extra });
  const slots = [{ id: '0000006d61696e00', type: 'password', created: now, m: 65536, t: 9, main: true }, { id: 'aa', type: 'fido', label: 'Demo key', created: now }, { id: 'cc', type: 'recovery', created: now }];
  const V = globalThis.__fakeVault = { reqs: [], calls: [], answers: {}, vaults: [], fresh: -1 };
  // one more vault, as lord-server lists it, with what its lord-vault says
  V.add = (no, title, color, icon, file, folder, extra) => {
    const v = { no, mark: no ? String(no).padStart(32, '0') : '', title, color, icon, typed: false, used: now - V.vaults.length, kind: 'kdbx', state: 'ok', disk: '', removable: false, file, folder, open: false, items: [], ...extra };
    V.vaults.push(v);
    return v;
  };
  V.main = (v) => ({ exists: true, unlocked: v.open, count: v.items.length, autolock: 300, places: true, format: v.kind, mainKey: 'password', kdf: { alg: 'argon2', mib: 64, passes: 9 }, slots,
    place: { ok: true, state: v.state, kind: v.kind, disk: v.disk, removable: v.removable, name: v.file, folder: v.folder }, ...(v.open ? v.look : null), ...v.more });
  V.items = E;
  const of = (no) => V.vaults.find((v) => v.no === no);
  const out = [];
  const listed = () => V.vaults.filter((v) => v.no !== V.fresh).map(({ items, more, look, ...v }) => v);
  const event = (e, no) => out.push({ id: 0, kind: 'evt', data: e, ...(no ? { vault: no } : {}) });
  V.event = event;
  V.changed = () => out.push({ id: 0, kind: 'vaults', vault: 0, data: { max: 16, save: 0, vaults: listed() } });
  V.lock = (v) => { v.open = false; event({ ev: 'locked', v: 'main' }, v.no); V.changed(); };
  const full = (e) => ({ ...e, pwch: now - 20 * DAY, f: [{ k: 'username', t: 'text', v: e.sub }, { k: 'password', t: 'hidden', has: true }, { k: 'url', t: 'url', v: e.url }], tags: [], att: [], hist: [] });
  const answer = (op, q, no) => {
    const v = of(no);
    if (op in V.answers) { const a = V.answers[op], r = typeof a === 'function' ? a(q, no) : a; if (r) return r; }
    if (!v) return { ok: false, error: 'failed' };
    if (op === 'unlock' || op === 'create') { v.open = true; if (V.fresh === no) V.fresh = -1; event({ ev: 'unlocked', v: 'main' }, no); V.changed(); return op === 'create' ? { ok: true, recovery: 'ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH' } : { ok: true }; }
    if (op === 'vault-look') { v.look = { title: q.title, color: q.color, icon: q.icon }; return { ok: true }; }
    if (op === 'lock') { V.lock(v); return { ok: true }; }
    if (op === 'move-give') { V.given = { no, items: v.items.filter((e) => q.ids.includes(e.id)) }; return { ok: true, count: V.given.items.length }; }
    if (op === 'move-take' && V.part && !q.part) return { error: 'part', what: V.part };
    if (op === 'move-take') { const got = V.given.items.map((e) => ({ ...e, id: `f${e.id.slice(1)}` })); v.items.push(...got); return { ok: true, saved: !V.waits, items: got.map((e, i) => ({ from: V.given.items[i].id, id: e.id, sum: 'a'.repeat(32) })) }; }
    if (op === 'move-drop') { const n = v.items.length; v.items = v.items.filter((e) => !q.items.some((x) => x.id === e.id)); return { ok: true, gone: n - v.items.length }; }
    return op === 'status' ? { ok: true, main: V.main(v), login: { exists: true, unlocked: true, slots: [] } }
      : op === 'list' ? { ok: true, meta: { kdbxOffer: 1 }, cats: [], tags: [], entries: q.v === 'login' ? [] : v.items }
      : op === 'get' ? { ok: true, entry: full(v.items.find((e) => e.id === q.id)) } : op === 'report' ? { ok: true, weak: [], reused: [], old: [] } : op === 'strength' ? { ok: true, score: 4, bits: 90 } : { ok: true };
  };
  let id = 0, token = 40;
  const place = (kind, a, b) => (V.placeError ? { error: V.placeError } : kind === 'suggested' ? { token: ++token, folder: `~/${a}`, name: b, removable: false, fat: false }
    : { token: ++token, folder: '~/Family', name: a || 'Family.kdbx', removable: false, fat: false });
  const vaults = (verb, ...a) => {
    V.calls.push([verb, ...a]);
    if (V.errors?.[verb]) return { error: V.errors[verb] };
    if (verb === 'list') return { max: 16, save: 0, vaults: listed() };
    if (verb === 'open') { const v = of(a[0]); return v ? { ok: true } : { error: 'failed' }; }
    if (verb === 'new') { const no = Math.max(...V.vaults.map((v) => v.no)) + 1; V.add(no, a[0], a[1], a[2], `${a[0]}.kdbx`, '~/Passwords', { used: now + no }); V.fresh = no; return { no }; }
    if (verb === 'pipe') return { no: 77 };
    if (verb === 'set') { const v = of(a[0]); Object.assign(v, { title: a[1], color: a[2], icon: a[3], typed: !!a[4] }); V.changed(); return { ok: true }; }
    if (verb === 'left') { if (V.fresh === a[0]) { V.vaults = V.vaults.filter((v) => v.no !== a[0]); V.fresh = -1; } return { ok: true }; }
    if (verb === 'remove') { V.vaults = V.vaults.filter((v) => v.no !== a[0]); V.changed(); return { ok: true }; }
    if (verb === 'lock') { for (const v of V.vaults) if (v.open) V.lock(v); return { ok: true }; }
    if (verb === 'links') return { links: V.links || [] };
    if (verb === 'unlink') { V.links = V.links.filter((l) => l.id !== a[0]); return { ok: true }; }
    if (verb === 'rename') { V.links = V.links.map((l) => (l.id === a[0] ? { ...l, name: a[1] } : l)); return { ok: true }; }
    if (verb === 'same') return { no: V.same ?? -1 };
    if (verb === 'copy-of') return { no: V.copyOf ?? -1 };
    if (verb === 'bring') { V.placeError = null; return { token: ++token, folder: `~/${a[0]}`, name: 'Loose.kdbx' }; }
    return { error: 'bad-request' };
  };
  const vault = { appMode: true, place, vaults, available: () => true, request: (j, o) => { const q = JSON.parse(j), no = o?.vault || 0; V.reqs.push({ ...q, vault: no }); const d = answer(q.op, q, no); ++id; if (d) out.push({ id, kind: 'rep', data: d, ...(no ? { vault: no } : {}) }); return id; },
    poll: () => (out.length ? JSON.stringify(out.splice(0)) : null), pending: () => out.length, lock: () => {}, fidoDevices: () => [], fidoAttach: () => ({ ok: true, name: 'Demo key' }), promptDone: () => {} };
  try { Object.defineProperty(lord, 'vault', { value: vault, configurable: true, writable: true }); } catch (e) { lord.vault = vault; }
})();
// and LordOS's questions, as server/src/ui/js_webpw.c gives them
(function () {
  const W = globalThis.__fakeWebpw = { q: null, said: [], show(q) { W.q = q; globalThis.__lordWebpw({ ev: 'sheet' }); } };
  const webpw = { sheet: () => W.q, answer: (n, what, more) => { W.said.push([n, what, more]); W.q = null; globalThis.__lordWebpw({ ev: 'sheet' }); return true; } };
  try { Object.defineProperty(lord, 'webpw', { value: webpw, configurable: true, writable: true }); } catch (e) { lord.webpw = webpw; }
})();
