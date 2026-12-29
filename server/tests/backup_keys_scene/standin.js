// standin.js — goes before the theme bundle in tests/app_scene_headless.sh backup_keys_scene (a test tool, never shipped): backup_jobs_scene's made-up lord.backup,
// disks and home, and with them the key sets, the questions about them, this computer's keyboard (secret fields that hold a count and no text) and a security key that
// doesn't exist. IT ENCRYPTS NOTHING, and no key of this computer is looked at.
import '../backup_jobs_scene/pre.js';
import { installSafeStandin as jobs } from '../backup_jobs_scene/standin.js';

function keyboard() {
  const fields = new Map();
  let next = 1, keys = 0;
  lord.secret = {
    add: () => { fields.set(next, 0); return next++; }, open: () => 0, focus: (h) => { keys = h && fields.has(h) ? h : 0; return !h || fields.has(h); }, close: (h) => { if (keys === h) keys = 0; return fields.delete(h); },
    chars: (h) => fields.get(h) || 0, same: (a, b) => a !== b && fields.has(a) && fields.has(b) && fields.get(a) === fields.get(b),
    check: (h, rule) => (rule === 'strength' && fields.get(h) ? { score: Math.min(4, Math.floor(fields.get(h) / 4)), bits: fields.get(h) * 5, common: false } : null), paste: () => false, caps: () => false, usable: () => true,
  };
  globalThis.__appScene.type = (n) => { if (!keys) return false; for (let i = 0; i < n; i++) { fields.set(keys, fields.get(keys) + 1); globalThis.__lordSecret(keys, 'change', fields.get(keys)); } return true; };
  // the recovery key is kept out of every capture: here it is made up, and its picture is wanted
  const real = lord.setProp;
  lord.setProp = (id, k, v) => (k === 'protected' ? undefined : real(id, k, v));
}

export const RECOVERY = 'XK4RT-9MWQ2-H7CPD-3VNYB-T8FJA-6ZRGE-W2QKM-5DHXU';
export function installSafeStandin() {
  jobs();
  keyboard();
  const b = globalThis.__appScene.b, day = 86400, now = Math.round(Date.now() / 1000), asked = [];
  const ID = '0123456789abcdef0123456789abcdef';
  const hex = (s) => [...s].reduce((h, c) => (h * 33 + c.charCodeAt(0)) >>> 0, 5381).toString(16).padStart(8, '0').repeat(4);
  const way = (kind, name = '', pin = false, ago = 40) => ({ kind, id: kind === 'key' || kind === 'both' ? hex(`${name}${ago}`) : '', name, pin, added: now - ago * day });
  const SETS = {
    password: [way('password')], key: [way('key', 'YubiKey 5C NFC', true)], both: [way('both', 'YubiKey 5C NFC', true)], two: [way('both', 'YubiKey 5C NFC', true), way('both', 'La del cajón', true, 3)], three: [way('both', 'YubiKey 5C NFC', true), way('both', 'La del cajón', true, 3), way('both', 'La de la oficina', false, 2)], twins: [way('both', 'YubiKey 5C NFC', true), way('both', 'YubiKey 5C NFC', true, 3)], bare: [way('key', 'YubiKey 5C NFC', false)],
  };
  const MODE = { two: 'both', three: 'both', twins: 'both', bare: 'key' };
  const set = (k, more) => ({ id: ID, sha: hex(k).repeat(2), n: 2, mode: MODE[k] || k, made: now - 40 * day, mine: true, open: 0, ways: [...SETS[k], way('recovery')], computers: [{ name: 'pc-ana', added: now - 40 * day, this: true }], ...more });
  let op = null, n = 0;
  Object.assign(b.api, {
    keysAsk: (q, fields) => { asked.push({ q, fields: Object.keys(fields).sort() }); op = { id: ++n, st: 'work', left: 0, code: '', recovery: '', set: '' }; b.patch({}); return n; },
    keysOp: () => (op ? { ...op } : null),
    keysNoted: (id) => { if (op?.id === id) { op = { ...op, st: 'done', recovery: '', set: ID }; b.patch({ keySets: b.st.keySets?.length ? b.st.keySets : [set('password')] }); } },
    keysCancel: (id) => { if (op?.id === id) op = { ...op, st: 'error', code: 'cancelled', recovery: '' }; },
    keysLook: (paths) => { asked.push({ look: paths }); b.patch({ look: { busy: !b.disk, list: b.disk || [] } }); },
    keysLock: () => { b.patch({ keySets: (b.st.keySets || []).map((s) => ({ ...s, open: 0 })) }); },
  });
  Object.assign(b, {
    ID, asked, RECOVERY, disk: null, WAYS: (k) => ({ id: ID, n: 3, mode: MODE[k] || k, ways: [...SETS[k], way('recovery')].map(({ kind, pin }) => ({ kind, pin })) }),
    // what lord-server would say next
    op: (o) => { op = { ...op, left: 0, code: '', ...o }; b.patch({}); },
    // a job whose destination has them
    keyed: (k, more, d) => { b.load('one'); b.edit((c) => { Object.assign(c.jobs[0].dests[0], { encrypt: true, keys: ID }); return c; }); b.set(b.cfg.jobs[0].dests[0].id, { encrypted: true, keys: ID, ...d }); b.patch({ keySets: [set(k, more)] }); },
  });
  // the security key that is plugged in: null none, or what lord.safe.keyState says of one
  let key = null;
  b.key = (k) => { key = k; globalThis.__lordSafe(0, 'keys', '{}'); };
  b.plug = (sdk) => {
    sdk.safes.keyState = () => Promise.resolve(key ? { keys: 1, name: 'YubiKey 5C NFC', tries: 8, min: 4, ...key } : { keys: 0 });
    sdk.safes.keyPin = () => Promise.resolve({ tries: 8 });
  };
}
