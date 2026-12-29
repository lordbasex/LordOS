// pre.js — goes before the theme bundle in tests/app_scene_headless.sh openways_scene (a test tool, never shipped): which text each node shows, and a
// stand-in for this computer's keyboard (lord.secret: fields that hold a count and no text). Made-up data, no safe and no key.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  { const real = lord.createNode; lord.createNode = (...a) => { const id = real(...a); texts.delete(id); parent.delete(id); return id; }; }
  wrap('setText', (id, s) => texts.set(id, String(s).replace(/\u200f/g, '')));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  wrap('removeChild', (p, c) => { if (parent.get(c) === p) parent.delete(c); });
  { const real = lord.setProp; lord.setProp = (id, k, v) => (k === 'protected' ? undefined : real(id, k, v)); }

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
  // the keyboard: n characters into the field that has the keys, or a key of its own ('tab', 'submit', 'cancel')
  const type = (n) => { if (!keys) return false; for (let i = 0; i < n; i++) { fields.set(keys, fields.get(keys) + 1); tell(keys, 'change'); } return true; };
  const word = (what) => { const h = keys; if (h) tell(h, what); return !!h; };

  // no name of the computer it runs on in the pictures
  { const real = lord.system.info; lord.system.info = () => ({ ...real(), hostname: 'lordos', user: 'alex' }); }
  globalThis.__appScene = { texts, parent, type, word };
})();
