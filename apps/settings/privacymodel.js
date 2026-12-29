// privacymodel.js — which apps Settings → Privacy lists under a permission, and the choices each row offers (Privacy.jsx).
// Pure; tested by server/tests/privacy_model_test.mjs.
//
//   privacyApps(perm, { packages, systemApps, decisions, listed, nameOf })   [[id, name]] in order: the packages and the
//       built-in (system) apps whose manifest declares the permission, then any app with a saved decision. A built-in app
//       is listed even before it asked (GitHub #219: Screenshots was missing until a decision existed, so a denied capture
//       could not be allowed from here).
//   permChoices(builtinDefault)   ['allow', 'ask', 'deny'], or ['allow', 'deny'] for a permission a built-in app starts
//       with (Screenshots' screen): "ask" would only bring the default back, so the person allows it or doesn't.
//   isLinuxScreen(id, perm), rowChoices(id, perm, builtinDefault)   a Linux program's row under the screen, and each row's buttons

export function privacyApps(perm, { packages = [], systemApps = [], decisions = [], listed = () => true, nameOf = (id) => id } = {}) {
  const set = new Map();
  const declares = (a) => Array.isArray(a?.permissions) && a.permissions.includes(perm);
  for (const p of packages) if (declares(p)) set.set(p.id, p.name || p.id);
  for (const a of systemApps) if (a && a.system && !a.package && declares(a) && !set.has(a.id)) set.set(a.id, nameOf(a.id, perm));
  for (const d of decisions) if (d.perm === perm && listed(d)) set.set(d.app, nameOf(d.app, perm));
  return [...set.entries()];
}

export const permChoices = (builtinDefault) => (builtinDefault === 'allow' ? ['allow', 'deny'] : ['allow', 'ask', 'deny']);

// A Linux program's or a Flatpak app's permission to share the screen (server/src/sec/castperm.h): a row once it was asked
// about. Yes means that the person chooses what to show each time, so that is what the button says; without asking
// ("screen-whole") is a yes with no chooser for the whole screen.
export const isLinuxScreen = (id, perm) => perm === 'screen' && /^(desktop|flatpak):[A-Za-z0-9_][A-Za-z0-9._-]*$/.test(String(id || ''));
// [[value, text key]] of a row
export function rowChoices(id, perm, builtinDefault) {
  if (isLinuxScreen(id, perm)) return [['allow', 'privacy.eachTime'], ['whole', 'privacy.wholeShort'], ['deny', 'privacy.deny']];
  const label = { allow: 'privacy.allowShort', ask: 'privacy.askShort', deny: 'privacy.denyShort' };
  return permChoices(builtinDefault).map((k) => [k, label[k]]);
}
// Which of its three a Linux program's row is on, and choosing one: true when it was written down. perms: the SDK's.
export const screenValue = (perms, id) => { const v = perms.get(id, 'screen'); return v === 'allow' && perms.get(id, 'screen-whole') === 'allow' ? 'whole' : v; };
export function screenSet(perms, id, v) {
  if (v !== 'whole') return !!perms.set(id, 'screen', v);           // lord-server turns the other off with any answer
  if (perms.get(id, 'screen') !== 'allow' && !perms.set(id, 'screen', 'allow')) return false;
  return !!perms.set(id, 'screen-whole', 'allow');
}
