// menumodel.js — Settings' menus, their pure part (docs/SETTINGS-MENUS.md; node-tested by
// server/tests/settings_menu_test.mjs): the icon of each section in the main column, the groups and rows of every page
// that has pages of its own, and the row a link, a visit or a search opens. menus.jsx adds what a row says at its end;
// sdk/settingsmenu.jsx draws them.
//
// A row's id is the place inside its section (subpage.js: "ai/voice", "privacy/camera") and what a link names:
// wm.open('settings', { args: { section: 'privacy', page: 'camera' } }). Lower case letters only, "/" once at most.
// To add a section to the main column: its entry in index.jsx GROUPS, and its icon here.

// ---- the main column ----

// section → a name of assets/symbols. One without an entry gets the gear.
export const SECTION_ICON = Object.freeze({
  general: 'general', appearance: 'appearance', wallpaper: 'image', dock: 'dock', displays: 'display',
  network: 'globe', bluetooth: 'bluetooth', sound: 'sound', notifications: 'bell', printers: 'printer', clipboard: 'clipboard', sharing: 'share', cloud: 'cloud',
  language: 'language', datetime: 'clock', keyboard: 'keyboard', trackpad: 'mouse', defaultapps: 'defaultapps', webapps: 'webapps', flatpak: 'box', android: 'phone', ai: 'sparkle',
  battery: 'battery', power: 'bolt', cooling: 'fan', firmware: 'cpu', gpus: 'gpu', privacy: 'lock', users: 'person', updates: 'refresh', session: 'exit',
});
export const sectionIcon = (id) => (Object.prototype.hasOwnProperty.call(SECTION_ICON, id) ? SECTION_ICON[id] : 'gear');

// ---- the pages with pages of their own ----

const row = (id, icon, label, more) => Object.freeze({ id, icon, label, ...more });
const group = (id, title, rows, more) => Object.freeze({ id, title, rows: Object.freeze(rows), ...more });

// home: the row a page without one opens on ("ai" is "ai/overview"); without home, the row used last while the window
// is open, else the first. label and title: text keys. never: the person's own at every level of Hands. slot: a row that
// is there only while something of another app is registered for it (sdk/privacy.js registerPrivacySection). own: a group
// whose rows are the person's own things (accounts, connections), filled in by menus.jsx; it matches their ids, which are
// told from the fixed ones by their form.
export const MENUS = Object.freeze({
  ai: Object.freeze({
    home: 'overview',
    groups: Object.freeze([
      group('top', null, [row('overview', 'overview', 'sysinfo.tab.overview')]),
      group('functions', 'settings.menu.functions', [row('writing', 'pencil', 'writing.name'), row('sentinela', 'shield', 'sentinela.name')]),
      group('abilities', 'settings.menu.abilities', [row('brain', 'brain', 'settings.aiStore.cap.brain'), row('ear', 'ear', 'settings.aiStore.cap.ear'),
        row('voice', 'voice', 'settings.aiStore.cap.voice'), row('eye', 'eye', 'settings.aiStore.cap.eye'), row('img', 'image', 'settings.aiStore.cap.img')]),
      // handspagemodel.js HANDS_PAGES
      group('hands', 'settings.menu.hands', [row('hands/claude', 'terminal', 'hands.settings.agentClaude'), row('hands/alma', 'hand', 'hands.settings.agentAlma'),
        row('hands/other', 'apps', 'hands.settings.agentOther'), row('hands/installed', 'list', 'settings.menu.skillsInstalled'),
        row('hands/available', 'download', 'settings.menu.skillsAvailable'), row('hands/settings', 'gear', 'settings.menu.handsSettings'),
        row('hands/audit', 'logs', 'hands.settings.auditTitle')], { never: true }),
    ]),
  }),
  privacy: Object.freeze({
    groups: Object.freeze([
      group('senses', 'settings.menu.senses', [row('screen', 'display', 'shell.capture.what.screen'), row('camera', 'camera', 'privacy.perm.camera'), row('microphone', 'mic', 'privacy.perm.microphone')]),
      group('things', 'settings.menu.things', [row('files', 'folder', 'settings.menu.files'), row('clipboard', 'clipboard', 'privacy.perm.clipboard')]),
      group('control', 'settings.menu.control', [row('remote', 'remote', 'privacy.perm.remote-input'), row('shortcuts', 'keyboard', 'privacy.perm.shortcuts'), row('apps', 'launch', 'settings.menu.apps'),
        row('usb', 'usb', 'sysinfo.section.usb'), row('bluetooth', 'bluetooth', 'privacy.perm.bluetooth'), row('vr', 'headset', 'settings.menu.vr')]),
      group('connection', 'settings.sharing.video', [row('network', 'globe', 'privacy.perm.network'), row('rules', 'rules', 'settings.menu.rules', { slot: true }),
        row('blocklists', 'block', 'firewall.lists.title', { slot: true }), row('activity', 'activity', 'settings.menu.activity', { slot: true })]),
      group('notices', 'settings.menu.notices', [row('notifications', 'bell', 'privacy.perm.notifications'), row('baritem', 'baritem', 'settings.menu.baritem'), row('idle', 'away', 'settings.menu.idle')]),
      group('security', 'passwords.report.title', [row('history', 'history', 'settings.history.title')]),
    ]),
  }),
  cloud: Object.freeze({
    home: 'overview',
    groups: Object.freeze([
      group('top', null, [row('overview', 'overview', 'sysinfo.tab.overview')]),
      group('accounts', 'cloud.accounts', [], { own: /^c[0-9a-f]{8}$/ }),                          // an account's id (docs/CLOUD.md 7.1)
      group('all', 'settings.menu.forAll', [row('computer', 'computer', 'settings.menu.computer'), row('speed', 'speed', 'settings.menu.speed'), row('service', 'info', 'settings.menu.service')]),
    ]),
  }),
  network: Object.freeze({
    groups: Object.freeze([
      group('connections', 'network.connections', [row('wifi', 'wifi', 'network.type.wifi')], { own: /^if:[^/\s]{1,15}$/ }),   // an interface's name
      group('private', 'settings.menu.private', [row('vpn', 'vpn', 'passwords.cat.vpn')]),
    ]),
  }),
  sharing: Object.freeze({
    groups: Object.freeze([
      group('desktop', 'settings.sharing.remote', [row('access', 'remote', 'settings.menu.access'), row('people', 'person', 'settings.sharing.access'),
        row('connection', 'globe', 'settings.sharing.video'), row('now', 'activity', 'settings.sharing.connected')]),
      group('terminal', 'prefs.defaults.cat.terminal', [row('login', 'terminal', 'imager.done.ssh'), row('root', 'lock', 'settings.users.admin')]),
      group('files', 'privacy.perm.files', [row('folders', 'folder', 'settings.sharing.fs.folders'), row('passwords', 'lock', 'machines.cfg.sec.secrets')]),
    ]),
  }),
});

const own = (o, k) => (typeof k === 'string' && Object.prototype.hasOwnProperty.call(o, k) ? o[k] : null);
export const menuOf = (section) => own(MENUS, section);
export const hasMenu = (section) => !!menuOf(section);
const rowsOf = (groups) => groups.flatMap((g) => g.rows);
export const menuRows = (section) => { const m = menuOf(section); return m ? rowsOf(m.groups) : []; };

// The row a place shows, among the rows there are now (groups: menus.jsx's, without the ones that have nothing to show):
// the place's own; else home; else the one used last; else the first. null without rows.
export function rowOf(section, groups, sub, last = null) {
  const rows = rowsOf(groups);
  const has = (id) => typeof id === 'string' && rows.some((r) => r.id === id);
  if (has(sub)) return sub;
  const home = menuOf(section)?.home;
  return has(home) ? home : has(last) ? last : rows.length ? rows[0].id : null;
}
// Is this row the person's own at every level of Hands (the group it is in)?
export const rowNever = (groups, id) => groups.some((g) => !!g.never && g.rows.some((r) => r.id === id));

// The place a link's page names, or null (no page, or one that this section doesn't have: the link then opens the
// section as if it had none). "hands" alone is a place that handsnav.js turns into one of its pages.
export function linkPlace(section, page) {
  if (typeof page !== 'string') return null;
  if (section === 'ai' && page === 'hands') return page;
  return menuRows(section).some((r) => r.id === page) || (menuOf(section)?.groups || []).some((g) => g.own && g.own.test(page)) ? page : null;
}
// What the visits remember (the mouse's Back): with the menu beside the page, the row shown, so that opening a section and
// choosing the row it was on already are one visit; the home row is the section alone. In a narrow window the place as it
// is: the menu (no row) and each row are visits of their own.
export const visitOf = (section, column, shown, sub) => (column ? (shown === menuOf(section)?.home ? null : shown) : sub);
