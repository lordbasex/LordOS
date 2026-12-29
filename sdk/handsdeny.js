// handsdeny.js — the surfaces an AI agent (Hands, docs/HANDS.md "Never") never reads, clicks, types into or sees, in one
// place: what changes accounts, passwords, remote access, permissions, security, software or the session is the
// person's own. Tested by server/tests/hands_deny_test.mjs: every key names a real Settings page or app, so a dead key
// fails the build.
//
// Besides these lists, a node is out of an agent's reach when it (or a node it is in) is marked handsDeny (every
// destructive ConfirmDialog, the theme-trust dialog, the power dialog, Settings → AI → Hands, the Hands prompt and
// banner), protected (password fields, protected windows) or in the system band (sdk/layers.js 100 and up).

// Settings' pages (apps/settings/index.jsx SECTIONS): network (Wi-Fi and VPN credentials), sharing (remote desktop, SSH,
// screen-sharing grants), cloud (accounts), privacy (permissions, the firewall and its rules), users (accounts and
// passwords), webapps, flatpak and android (installing and removing), updates, session.
export const PERSON_ONLY_SETTINGS = Object.freeze(['network', 'sharing', 'cloud', 'privacy', 'users', 'webapps', 'flatpak', 'android', 'updates', 'session']);

// Whole apps (apps/<id>): the Store (software), Passwords (the vault and the keyring), Backups (destinations and their
// encryption), Disks and Imager (formatting and writing disks), the installer, the remote desktop client (credentials),
// the three apps that turn the camera or the microphone on (Camera, LordOS Studio, the Voice Recorder; see CAPTURE_APPS),
// and Force Quit (QA Round 11, HF-1: it ends any of the person's apps without asking, and what was not saved is lost;
// person-only, so an agent's input neither opens it from the crown or Start menu or its ❖⌥Esc, nor uses a window of it
// the person opened, below `full`; the app's own button is final as well).
export const PERSON_ONLY_APPS = Object.freeze(['store', 'passwords', 'backup', 'disks', 'imager', 'installer', 'remote-desk', 'camera', 'studio', 'recorder', 'forcequit', 'safe-settings']);

export const settingsPageDenied = (id) => PERSON_ONLY_SETTINGS.includes(id);
export const appDenied = (id) => PERSON_ONLY_APPS.includes(String(id || '').split('#')[0]);

// The person-only surfaces the person may lend to an agent for one window (docs/HANDS.md "Preparing a window", approved
// by the maintainer on 2026-11-28): the agent prepares them, the final control (handsFinal) stays the person's. Only those
// whose final controls were audited and marked; every other one stays closed (handsDeny true). Passwords and the Store
// are never lent.
export const LENDABLE_SETTINGS = Object.freeze(['network', 'cloud', 'webapps', 'users']);
export const LENDABLE_APPS = Object.freeze(['backup', 'disks']);
export const appLendable = (id) => LENDABLE_APPS.includes(String(id || '').split('#')[0]);
// (maintainer, 2026-12-02) Settings → Privacy (permissions, the firewall and its rules) and Settings → Sharing (remote
// desktop, SSH, screen-sharing grants) are out at every level: never lent, never opened at `full`. They decide what
// everything else, an agent included, may reach.
export const NEVER_SETTINGS = Object.freeze(['privacy', 'sharing']);
export const settingsPageNever = (id) => NEVER_SETTINGS.includes(id);
// A deep link into Settings that lands on a page no level opens (wm.open('settings', { args: { section } })): refused to
// an agent's input as a launch is (sdk/hands.jsx agent launch gate). A section that isn't a plain string: refused too.
export const deepLinkNever = (app, args) => {
  if (String(app || '').split('#')[0] !== 'settings' || !args || typeof args !== 'object') return false;
  if (!Object.prototype.hasOwnProperty.call(args, 'section')) return false;
  const sec = args.section;
  return typeof sec !== 'string' || settingsPageNever(sec);
};
// the handsDeny value for a Settings page and an app's window: 'never' (no level opens it), 'person' (lendable), true
// (person-only, opened only at `full`), undefined (not person-only)
export const settingsPageDeny = (id) => (settingsPageDenied(id) ? (settingsPageNever(id) ? 'never' : LENDABLE_SETTINGS.includes(id) ? 'person' : true) : undefined);
// (step 2 of the Hands plan, 2026-12-01: levels) What no level opens, `full` included: the Passwords app (sign-ins and
// secrets go through the handoff, the person's own hands). Its window's handsDeny is 'never'. Settings → AI → Hands, the
// Hands prompts and the permission sheets mark themselves 'never' where they are drawn.
// (maintainer, 2026-12-04) The camera and the microphone are the person's at every level: opening the Camera or LordOS
// Studio starts the camera, the Voice Recorder's one action starts the microphone, and what they make is a photo or a
// recording of the person and the room. `full` opens every person-only app that is not 'never', so these three are
// 'never' like Passwords: not opened, not read, not clicked, not lent, black in a screenshot. The natives that start a
// camera or a microphone or take a capture are refused to an agent's input as well (hands.c hands_native_guard), for
// every other path to them (Studio's popover in the bar, a window the person left open, an app of tomorrow).
export const CAPTURE_APPS = Object.freeze(['camera', 'studio', 'recorder']);
export const NEVER_APPS = Object.freeze(['passwords', 'safe-settings', ...CAPTURE_APPS]);
export const appNever = (id) => NEVER_APPS.includes(String(id || '').split('#')[0]);
// (QA round 8, A-3) the reason an agent's press of a launcher's row or tile of such an app is refused with: what open_app
// says (the launch gate's word in sdk/hands.jsx), not the final step's own
export const appPersonOnlyWhy = (id) => (appDenied(id) ? (appNever(id) ? 'person-only' : 'hidden-from-agent') : undefined);
export const settingsPageWhy = (id) => (settingsPageDenied(id) ? (settingsPageNever(id) ? 'person-only' : 'hidden-from-agent') : undefined);
export const appDeny = (id) => (appDenied(id) ? (appNever(id) ? 'never' : appLendable(id) ? 'person' : true) : undefined);

// (QA Round 11, HF-1) an AI agent's input is being delivered now and its level is below `full`: the natives' check for a
// step that ends one of the person's apps or processes, or throws away what they had not saved, whatever drew the
// control (Force Quit, Sentinela's End and block, a machine's shutdown from an alert). The person's own input, and an
// agent at `full` (which reaches person-only places, each action `danger` in the trail), are let through. The caller
// answers the agent's call with lord.hands.refuseInput('hidden-from-agent') (refuseAgentInput below).
export function agentInputBelowFull() {
  try {
    if (typeof lord === 'undefined' || typeof lord.hands?.injecting !== 'function' || !lord.hands.injecting()) return false;
    return !(typeof lord.hands.agentOpen === 'function' && lord.hands.agentOpen());
  } catch (e) { return true; }
}
export function refuseAgentInput(word = 'hidden-from-agent') {
  try { if (typeof lord !== 'undefined' && typeof lord.hands?.refuseInput === 'function') lord.hands.refuseInput(word); } catch (e) { /* refused anyway */ }
  return 'hands.refused';
}

// (maintainer, 2026-12-28) Which microphone or camera an app uses, and whether it records with one, is the person's at
// every level, as turning one on is: an agent that saved "record with the microphone" would have the person's own next
// recording listen. The controls are in a DenyView 'never' (sdk/sourcepicker.jsx, sdk/studio.jsx); this is the second
// layer, at every write of such a setting, for whatever reaches it (a toolbar's menu, a key, a control of tomorrow).
// patch without the changes to keys that an agent's input makes now, and that input refused; the rest of the patch
// stays, and so does turning one off (false). cur: what is saved.
export function capturePatch(cur, patch, keys) {
  const changed = keys.filter((k) => k in patch && patch[k] !== false && (patch[k] ?? '') !== (cur?.[k] ?? ''));
  if (!changed.length) return patch;
  let agent = false;
  try { agent = typeof lord !== 'undefined' && typeof lord.hands?.injecting === 'function' && !!lord.hands.injecting(); } catch (e) { agent = true; }
  if (!agent) return patch;
  refuseAgentInput('person-only');
  return Object.fromEntries(Object.entries(patch).filter(([k]) => !changed.includes(k)));
}
