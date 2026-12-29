// standin.js — a stand-in for lord.safe (sdk/safenative.js has the contract), for two tests of the screens: safes_files_scene.mjs
// and app_scene_headless.sh safes_scene. IT ENCRYPTS NOTHING: a "safe" here is a small text file, and "opening" it shows an
// ordinary folder. No bundle and no build has it. With the real lord-server: tests/safe_e2e.sh.
//
// It never sees a password either. It is given the secret fields' handles, as lord-server will be, and asks lord.secret
// what the desktop may ask: how many characters there are and whether two fields are the same. The "right" password is
// one as long as the one the safe was made with. Then it closes the fields, as the native will wipe them.
//
// globalThis.__safeStandin (the tests, a developer's console):
//   touch()                     the finger on the security key (or set touchMs: it comes by itself)
//   plug(on)                    the security key plugged in or not
//   set({ speed, touchMs, busy: { path: [{ app, file }] }, vaultLocked, fail, left, one, bare })     fail: the next call's error code
//                               left: what the disk leaves undone in the next change of its ways; one: it took one copy of the header
//                               bare: the next answer, whatever it says, in the place of the real one
//   add(path, safe)             a safe that is already there: { length, key, kept, size, used }
//   event(why)                  'sleep', 'lock', 'idle' (with minutes), 'signout': what lord-server does then
import { closesOn, closingOf, canRemove, PASSWORD_MIN, safeName } from '../../../sdk/safemodel.js';

export const STANDIN_MARK = 'LordOS safe stand-in: nothing in it is encrypted';
const CODE = ['7KQ2M', 'XW4TB', '9HRF3', 'C8VNZ', 'P5D1J', 'G6YSE', '2TKMA', 'R4BXQ'];

export function createSafeStandin({ say, secret, files, root, timer = setTimeout } = {}) {
  const made = new Map(), its = new Map(), open = new Map(), running = new Map(), ever = new Set();
  const k = { speed: 1, touchMs: 1500, busy: {}, vaultLocked: false, fail: null, left: null, one: false, bare: null, plugged: true };
  let next = 1, turn = 0, touched = null, ids = 0;
  // one change's answer, with what the disk left undone
  const half = (d) => { const { left, one, bare } = k; Object.assign(k, { left: null, one: false, bare: null }); return bare || { ...d, ...(left == null ? null : { left }), ...(one ? { one } : null) }; };
  const send = (id, what, data) => say(id, what, data ? JSON.stringify(data) : undefined);
  const later = (ms, fn) => timer(fn, Math.max(0, ms * k.speed));
  const recovery = () => { turn++; return CODE.map((_, i) => CODE[(i + turn - 1) % CODE.length]).join('-'); };
  const waysOf = (s) => [
    ...s.passwords.map((_, i) => ({ id: `p${i}`, kind: 'password', label: '', added: s.at })),
    ...s.keys.map((label, i) => ({ id: `k${i}`, kind: 'key', label, added: s.at })), { id: 'r', kind: 'recovery', label: '', added: s.at }];
  const chars = (h) => (h ? secret().chars(h) : 0);

  // one request: the fields are read once and closed whatever happens, then the steps, then the answer
  function run(fields, read, work) {
    const id = next++;
    let bad = null;
    try { if (k.fail) { bad = k.fail; k.fail = null; } else read(); } catch (e) { bad = e.code || 'failed'; }
    for (const h of Object.values(fields || {})) secret().close(h);
    const job = { over: false };
    running.set(id, job);
    const end = (what, data) => { if (job.over) return; job.over = true; running.delete(id); if (touched?.id === id) touched = null; send(id, what, data); };
    job.cancel = () => end('error', { code: 'cancelled' });
    const fail = (code, by) => end('error', { code, by, ...(code === 'pin' && k.tries ? { tries: k.tries } : null) });
    later(350, () => { if (job.over) return; if (bad) fail(bad); else work({ done: (d) => end('done', d), fail, id, job }); });
    return id;
  }
  const stop = (code) => { throw Object.assign(new Error(code), { code }); };
  // the security key's turn: plugged in, then a finger
  function key(ctx, then) {
    if (!k.plugged) { send(ctx.id, 'insert'); later(4000, () => { if (!ctx.job.over && !k.plugged) ctx.fail('no-key'); else if (!ctx.job.over) key(ctx, then); }); return; }
    send(ctx.id, 'touch');
    const go = () => { if (ctx.job.over || touched?.id !== ctx.id) return; touched = null; send(ctx.id, 'work'); later(500, () => { if (!ctx.job.over) then(); }); };
    touched = { id: ctx.id, go };
    if (k.touchMs != null) later(k.touchMs, go);
  }
  const rescued = [], dropped = [];
  const fresh = () => `5afe0000-0000-4000-8000-${String(++ids).padStart(12, '0')}`;
  // whose file it is: its uuid is in the file (files.id), as LUKS's is, so a safe that was moved is still itself, and another one in its old place is another
  const need = (path) => {
    if (!files.exists(path)) return null;
    const id = files.id?.(path) || '';
    let s = id ? its.get(id) : made.get(path);
    if (!s && files.isSafe(path)) s = { passwords: [12], keys: [], kept: false, size: 20 * 1024 ** 3, used: 3 * 1024 ** 3, at: 0, closing: closingOf() };
    if (!s) return null;
    s.uuid = s.uuid || id || fresh();
    if (!id) files.id?.(path, s.uuid);
    its.set(s.uuid, s); made.set(path, s);
    return s;
  };
  // the way that proves it: a password of the right length, the recovery key (47 or 40 characters), the key
  const right = (s, way, h) => (way === 'password' ? s.passwords.includes(chars(h)) : way === 'recovery' ? [47, 40].includes(chars(h)) : way === 'key' ? s.keys.length > 0 : false);
  const mountOf = (path) => `${root()}/${safeName(path)}`;
  const enter = (path) => { const mount = mountOf(path); files.folder(mount); ever.add(mount); open.set(path, mount); return mount; };
  const leave = (path) => { open.delete(path); };

  const safe = {
    list: () => [...open].map(([path, mount]) => ({ path, mount, readOnly: false })),
    wasOpen: () => ever.size > 0,
    mountOf: (p) => [...open.values()].find((m) => p === m || p.startsWith(`${m}/`)) || '',
    seen: (a, n) => { const m = [...open.values()].find((x) => a.startsWith(`${x}/`)); return m ? `${m}/.lordos-archives/${n}` : ''; },
    outside: (p) => files.exists(p) && ![...open.values()].some((m) => p === m || p.startsWith(`${m}/`)),
    info: (path) => run(null, () => { if (!need(path)) stop(files.exists(path) ? 'not-safe' : 'missing'); }, (c) => { const s = need(path); if (!s) { c.fail('missing'); return; } c.done({ uuid: s.uuid, size: s.size, used: s.used, kept: s.kept, closing: s.closing, ways: waysOf(s) }); }),
    create: (path, json, fields) => {
      const a = JSON.parse(json);
      let len = 0;
      return run(fields, () => {
        if (files.exists(path)) stop('exists');
        if (open.size >= 8) stop('too-many');
        if (a.password) {
          len = chars(fields.password);
          if (len < PASSWORD_MIN) stop('short');
          if (!secret().same(fields.password, fields.repeat)) stop('mismatch');
        } else if (!a.key) stop('failed');
      }, (c) => {
        const make = () => later(900, () => {
          if (c.job.over) return;
          files.write(path, `${STANDIN_MARK}\n`);
          made.set(path, { passwords: a.password ? [len] : [], keys: a.key ? ['YubiKey 5C NFC'] : [], kept: !!a.keep, size: a.size, used: 40 * 1024 ** 2, at: Date.now(), closing: closingOf() });
          c.done({ recovery: recovery(), mount: enter(path) });
        });
        if (a.key) key(c, make); else make();
      });
    },
    open: (path, json, fields) => {
      const { way } = JSON.parse(json);
      return run(fields, () => {
        const s = need(path);
        if (!s) stop(files.exists(path) ? 'not-safe' : 'missing');
        if (open.has(path)) return;
        if (open.size >= 8) stop('too-many');
        if (way === 'passwords') { if (k.vaultLocked) stop('vault-locked'); if (!s.kept) stop('not-kept'); return; }
        if (way !== 'key' && !right(s, way, fields[way])) stop('wrong');
        if (way === 'key' && !s.keys.length) stop('other-key');
        if ((k.damaged || []).includes(path)) stop('check');
      }, (c) => { const go = () => c.done(half({ mount: enter(path) })); if (way === 'key') key(c, go); else go(); });
    },
    close: (path) => run(null, () => { if (!open.has(path)) stop('missing'); }, (c) => { const by = k.busy[path]; if (by?.length) c.fail('busy', by); else { leave(path); c.done(k.spare ? { spare: k.spare } : {}); } }),
    cancel: (id) => { const j = running.get(id); if (!j) return false; if (j.stop) j.stop(); else j.cancel(); return true; },
    cancelRescue: (id) => { const j = running.get(id); if (!j) return false; j.cancel(); return true; },
    addWay: (path, json, fields) => {
      const a = JSON.parse(json);
      let len = 0;
      return run(fields, () => {
        const s = need(path);
        if (!s) stop('not-safe');
        if (a.kind === 'password') { len = chars(fields.password); if (len < PASSWORD_MIN) stop('short'); if (!secret().same(fields.password, fields.repeat)) stop('mismatch'); }
        proof(s, a.proof, fields);
      }, (c) => {
        const s = need(path);
        const add = () => { if (a.kind === 'password') s.passwords.push(len); else s.keys.push(a.label || 'YubiKey 5C NFC'); c.done(half({ ways: waysOf(s) })); };
        const then = () => (a.kind === 'key' ? key(c, add) : add());
        if (a.proof === 'key') key(c, then); else then();
      });
    },
    removeWay: (path, json, fields) => {
      const a = JSON.parse(json);
      return run(fields, () => {
        const s = need(path);
        if (!s) stop('not-safe');
        if (!canRemove(waysOf(s), a.id)) stop('last-way');
        // one that stays has to open it: never the one that goes (safevault.c)
        const n = Number(String(a.id).slice(1)), rest = (kind, l) => l.filter((_, i) => a.id !== `${kind}${n}` || i !== n);
        proof({ ...s, passwords: rest('p', s.passwords), keys: rest('k', s.keys) }, a.proof, fields);
      }, (c) => {
        const s = need(path), i = Number(String(a.id).slice(1));
        const go = () => { (String(a.id)[0] === 'p' ? s.passwords : s.keys).splice(i, 1); c.done(half({ ways: waysOf(s) })); };
        if (a.proof === 'key') key(c, go); else go();
      });
    },
    newRecovery: (path, json, fields) => {
      const a = JSON.parse(json);
      return run(fields, () => { const s = need(path); if (!s) stop('not-safe'); proof(s, a.proof, fields); },
        (c) => { const go = () => c.done(half({ recovery: recovery() })); if (a.proof === 'key') key(c, go); else go(); });
    },
    // a smaller copy beside it: its own two parts, with how far they are, and it can be stopped in the middle
    shrink: (path, json, fields) => {
      const { way, to } = JSON.parse(json);
      return run(fields, () => {
        const s = need(path);
        if (!s) stop('not-safe');
        if (open.has(path)) stop('in-use');
        if (files.exists(to)) stop('exists');
        if (way === 'passwords') { if (k.vaultLocked) stop('vault-locked'); if (!s.kept) stop('not-kept'); return; }
        if (way !== 'key' && !right(s, way, fields[way])) stop('wrong');
      }, (c) => {
        const s = need(path), total = s.used;
        const at = (part, n) => {
          if (c.job.over) return;
          if (n > 10) { if (part === 'copy') at('compare', 0); else { files.write(to, `${STANDIN_MARK}\n`); made.set(to, { ...s, uuid: '', passwords: [...s.passwords], keys: [...s.keys] }); c.done({ path: to, size: Math.round(s.used * 1.03), was: s.size, files: 1221 }); } return; }
          send(c.id, 'progress', { part, done: Math.round(total * n / 10), total });
          later(k.shrinkMs ?? 60, () => at(part, n + 1));
        };
        const go = () => at('copy', 0);
        if (way === 'key') key(c, go); else go();
      });
    },
    // the files of a damaged one: k.rescue { files, unread, how }, k.shares the folders shared, or 'unknown'
    rescue: (path, json, fields) => {
      const { way, to, cloud, unknown } = JSON.parse(json);
      return run(fields, () => {
        if (!need(path) || open.has(path)) stop('in-use');
        if (k.remote && !cloud) stop('cloud');
        if (k.shares === 'unknown' ? !unknown : (k.shares || []).some((p) => to.startsWith(`${p}/`))) stop(k.shares === 'unknown' ? 'share-unknown' : 'shared');
        if (way !== 'passwords' && way !== 'key' && !right(need(path), way, fields[way])) stop('wrong');
      }, (c) => {
        const r = { files: 1221, unread: 3, how: 'all', ...(k.rescue || {}) };
        const at = (n) => { if (c.job.over) return; if (n > 8) { rescued.push({ path: to, name: path.split('/').pop().slice(0, -5) }); c.done({ path: to, bytes: 5e9, ...r }); return; } send(c.id, 'progress', { part: 'rescue', done: 6e8 * n, total: 0 }); later(k.shrinkMs ?? 60, () => at(n + 1)); };
        // stopped: what had come out stays
        c.job.stop = () => { if (c.job.over) return; rescued.push({ path: to, name: path.split('/').pop().slice(0, -5) }); c.done({ path: to, bytes: 1, ...r, how: 'stopped' }); };
        at(0);
      });
    },
    rescued: () => rescued.map((x) => ({ ...x })),
    keepRescued: (path) => { const i = rescued.findIndex((x) => x.path === path); if (i >= 0) rescued.splice(i, 1); },
    dropRescued: (path) => run(null, () => { if (!rescued.some((x) => x.path === path)) stop('missing'); }, (c) => { rescued.splice(rescued.findIndex((x) => x.path === path), 1); dropped.push(path); c.done({}); }),
    grows: true,                                          // lord-server's SAFE_GROWS: a scene may turn it off
    publish: (json) => { k.published = json; return true; },
    setClosing: (path, json) => { const s = need(path); if (!s) return false; s.closing = closingOf(JSON.parse(json)); return true; },
  };
  function proof(s, way, fields) {
    if (way === 'key') { if (!s.keys.length) stop('other-key'); return; }
    if (!right(s, way, way === 'password' ? fields.proofPassword : fields.proofRecovery)) stop('wrong');
  }
  const control = {
    published: () => k.published || '[]',
    touch: () => { if (touched) touched.go(); },
    plug: (on) => { k.plugged = !!on; },
    set: (o) => Object.assign(k, o),
    // (a file that is there already stays the same safe: anew, another one)
    add: (path, s = {}) => {
      if (s.anew) files.id?.(path, fresh());
      const n = { uuid: files.id?.(path) || '', passwords: s.length ? [s.length] : [], keys: s.key ? [s.key] : [], kept: !!s.kept, size: s.size || 20 * 1024 ** 3, used: s.used || 0, at: s.at || 0, closing: closingOf(s.closing) };
      made.set(path, n);
      if (n.uuid) its.set(n.uuid, n);
    },
    openNow: (path) => { const mount = enter(path); send(0, 'opened', { path, mount }); return mount; },
    event: (why, minutes = 0) => {
      for (const path of [...open.keys()]) {
        if (!closesOn(need(path)?.closing, why, minutes)) continue;
        const by = k.busy[path];
        if (by?.length) send(0, 'left', { path, why, by });
        else { leave(path); send(0, 'closed', { path, why }); }
      }
    },
  };
  // for another stand-in over this one (tests/safe_settings_scene/nextcalls.js)
  return { safe, control, inner: { made, open, k, need, run, key, half, recovery, stop, chars, send, later, files, enter, secret: () => secret() } };
}

// the headless scene: over the real lord.fs and lord.secret; the "disks" are folders in ~/.cache/lordos-safe-standin
// more(safe, control, inner): what another one adds or puts in the place of these
export function installSafeStandin(more) {
  if (typeof lord === 'undefined' || lord.safe || typeof lord.appId === 'string') return;
  const there = (p) => { try { return lord.fs.stat(p); } catch (e) { return null; } };
  const { safe, control, inner } = createSafeStandin({
    say: (id, what, json) => globalThis.__lordSafe?.(id, what, json),
    secret: () => lord.secret,
    root: () => `${lord.fs.home()}/.cache/lordos-safe-standin`,
    files: {
      exists: (p) => !!there(p),
      isSafe: (p) => { try { return String(lord.fs.read(p, 'text')).startsWith(STANDIN_MARK); } catch (e) { return false; } },
      write: (p, text) => lord.fs.write(p, text),
      id: (p, id) => { if (id) { lord.fs.write(p, `${STANDIN_MARK}\n${id}\n`); return id; } try { return String(lord.fs.read(p, 'text')).split('\n')[1] || ''; } catch (e) { return ''; } },
      folder: (p) => { if (!there(p)) { const up = p.slice(0, p.lastIndexOf('/')); if (!there(up)) lord.fs.mkdir(up); lord.fs.mkdir(p); } },
    },
  });
  if (typeof more === 'function') more(safe, control, inner);
  lord.safe = safe;
  globalThis.__safeStandin = control;
  console.warn('safes: the stand-in is on: nothing is encrypted');
}
