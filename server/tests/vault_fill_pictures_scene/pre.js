// pre.js — goes before the theme bundle in tests/app_scene_headless.sh vault_fill_pictures_scene (a test tool, never shipped): made-up vaults
// in place of lord-vault's answers, a made-up server for Files, and a secret field that keeps nothing. The Terminal and what asks in it are real.
(function () {
  const setProp = lord.setProp; lord.setProp = (id, k, v) => (k === 'protected' ? undefined : setProp(id, k, v));
  if (lord.disks) lord.disks.list = () => [];
  lord.fs.mounts = lord.fs.volumes = () => [];
  // no name nor size of this computer in the pictures
  const info = lord.system.info; lord.system.info = () => ({ ...info(), hostname: 'laptop' });
  lord.fs.free = () => ({ total: 512e9, free: 214e9 });
  const F = globalThis.__fill = { vaults: [], list: [], out: [], calls: [], single: true, word: 'ok', saves: 'ok', late: [], save: 0 };
  const E = (vault, i, title, sub, host, cat = 'ssh') => ({ vault, id: String(i).padStart(32, '0'), title, sub, host, cat, url: '' });
  F.items = [E(0, 1, 'web-01 (10.0.0.20)', 'ana', '10.0.0.20'), E(0, 2, 'GitHub', 'ana@example.test', 'github.com', 'internet'), E(0, 3, 'NAS de casa', 'ana', 'nas.casa.test', 'network'),
    E(1, 1, 'web-01 (10.0.0.20)', 'deploy', '10.0.0.20'), E(1, 4, 'Panel de clientes', 'ana.ruiz', 'panel.example', 'internet'), E(2, 5, 'Router', 'admin', '10.0.0.1', 'network')];
  let id = 0x80000000, req = 0;
  const open = () => F.vaults.filter((v) => v.open);
  lord.vault.fillList = () => {
    if (F.single) return 0;
    const me = ++id, late = F.late.filter((no) => open().some((v) => v.no === no));
    F.out.push({ id: me, kind: 'rep', vault: 0, data: { ok: true, save: F.save, vaults: open().map(({ no, name }) => ({ no, name })), entries: F.items.filter((e) => open().some((v) => v.no === e.vault) && !late.includes(e.vault)), late } });
    return me;
  };
  lord.vault.available = () => true;
  lord.vault.request = (json) => {
    const q = JSON.parse(json), me = ++req;
    F.calls.push(q.op);
    F.out.push({ id: me, kind: 'rep', vault: 0, data: q.op === 'status' ? { ok: true, main: { exists: true, unlocked: F.first !== false }, login: { exists: true, unlocked: true } }
      : q.op === 'list' ? { ok: true, entries: F.items.filter((e) => e.vault === 0).map(({ vault, ...e }) => e) } : { ok: true, items: [] } });
    return me;
  };
  lord.vault.poll = () => { const o = F.out; F.out = []; return o.length ? o : null; };
  F.lock = (no) => { F.vaults.find((v) => v.no === no).open = false; };
  lord.term.fill = (sid, vault, entry) => {
    F.calls.push(['fill', vault, entry]);
    const shut = typeof vault === 'number' && !open().some((v) => v.no === vault);
    setTimeout(() => globalThis.__lordTerm(sid, 'fill', shut ? 'locked' : 'ok'), 60);
    return true;
  };
  lord.term.saveSecret = (sid, token, vault) => {
    F.calls.push(['save', vault]);
    const shut = typeof vault === 'number' && !open().some((v) => v.no === vault);
    setTimeout(() => globalThis.__lordTerm(sid, 'saved', shut ? 'locked' : 'ok'), 60);
    return true;
  };
  // a field that only counts, and a password kept that is none
  const chars = {}; let next = 1, seq = 0;
  F.typed = (h, n) => { chars[h] = n; globalThis.__lordSecret(h, 'change', n); };
  const later = (vault, fn) => { const me = ++seq; setTimeout(() => { const shut = !open().some((v) => v.no === vault); if (!shut) fn(); globalThis.__lordSecretAsync(me, shut ? 'locked' : 'ok', 0); }, 60); return me; };
  Object.assign(lord.secret, { usable: () => true, open: () => 0, add: () => { chars[next] = 0; F.field = next; return next++; }, focus: () => true, close: () => true, chars: (h) => chars[h] || 0, caps: () => false, check: () => false,
    fill: (h, from) => { F.calls.push(['field', from.vault, from.entry]); if (from.vault === undefined) { F.typed(h, 12); return 'ok'; } return later(from.vault, () => F.typed(h, 12)); },
    keep: () => 7, keepDrop: () => true, store: () => true,
    keepSave: (k, tag, target, entry, vault) => { F.calls.push(['keepSave', vault]); return vault === undefined ? 'ok' : later(vault, () => {}); } });
  Object.assign(lord.lan, { connect: () => true, connectPoll: () => JSON.stringify({ state: 'done', path: lord.fs.home() }) });
})();
