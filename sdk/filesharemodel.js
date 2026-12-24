// filesharemodel.js — folder sharing on the local network (Settings → Sharing, GitHub #528; docs/FOLDER-SHARING.md), pure:
// what the fileshare-status action said, what the page still needs before it can turn sharing on, and the arguments of the
// requests. Every rule here is a hint for the page: root checks all of it again (server/src/share).

export const NAME_MAX = 32;
export const PASSWORD_MIN = 10;
const RESERVED = ['global', 'homes', 'printers'];
const NAME = /^[\p{L}\p{N}_][\p{L}\p{M}\p{N} _.-]*$/u;

export const EMPTY = Object.freeze({ known: false, installed: false, on: false, active: false, broken: false, devices: 'recent', passwords: [], shares: [] });

// the action's LOG lines: "fileshare {…}", then "share {…}" for each one. A line that isn't JSON is left out.
export function parseStatus(lines) {
  const s = { ...EMPTY, passwords: [], shares: [] };
  for (const line of lines || []) {
    const text = String(line), i = text.indexOf(' ');
    let o;
    try { o = JSON.parse(text.slice(i + 1)); } catch (e) { continue; }
    if (!o || typeof o !== 'object') continue;
    if (text.slice(0, i) === 'fileshare') {
      Object.assign(s, { known: true, installed: o.installed === true, on: o.on === true, active: o.active === true, broken: o.broken === true,
        devices: o.devices === 'older' ? 'older' : 'recent', passwords: Array.isArray(o.passwords) ? o.passwords.map(String) : [] });
    } else if (text.slice(0, i) === 'share' && typeof o.name === 'string') {
      const people = {};
      for (const [k, v] of Object.entries(o.people && typeof o.people === 'object' ? o.people : {})) people[k] = v === 'rw' ? 'rw' : 'ro';
      s.shares.push({ name: o.name, owner: String(o.owner || ''), mine: o.mine === true, access: o.access === 'rw' ? 'rw' : 'ro', guests: o.guests === true,
        state: String(o.state || 'ok'), path: typeof o.path === 'string' ? o.path : '', people });
    }
  }
  return s;
}

// what is missing before sharing can be on, in the order the page asks for it: 'install', 'folder', 'password' or null
export function missing(s, user) {
  if (!s.installed) return 'install';
  if (!s.shares.length) return 'folder';
  // root wants a password for the owner of at least one folder; the person turning it on is asked for theirs first
  if (!s.shares.some((x) => s.passwords.includes(x.owner)) || (s.shares.some((x) => x.mine) && !s.passwords.includes(user))) return 'password';
  return null;
}

export const nameOk = (name) => {
  const n = String(name || '');
  return [...n].length <= NAME_MAX && NAME.test(n) && !/[ .]$/.test(n) && !RESERVED.includes(n.toLowerCase());
};

// a name for a folder, from its own: what isn't allowed becomes a space, and a name already used gets a number
export function nameFor(path, used = []) {
  const taken = new Set(used.map((n) => n.toLowerCase()));
  let n = String(path || '').split('/').filter(Boolean).pop() || '';
  n = [...n.replace(/[^\p{L}\p{M}\p{N} _.-]+/gu, ' ').replace(/\s+/g, ' ')].slice(0, NAME_MAX).join('').replace(/^[^\p{L}\p{N}_]+/u, '').replace(/[ .]+$/, '');
  if (!nameOk(n)) n = `Folder ${n}`.trim().slice(0, NAME_MAX).trim();       // i18n-ok: a name on the network, as "Folder 2"
  if (!taken.has(n.toLowerCase())) return n;
  for (let i = 2; ; i += 1) {
    const tail = ` ${i}`, m = [...n].slice(0, NAME_MAX - tail.length).join('') + tail;
    if (!taken.has(m.toLowerCase())) return m;
  }
}

// fileshare-folder's argument; people: { bob: 'ro', carla: 'rw' } (anything else: not on it)
export function folderArg({ name, path, access, people = {}, guests = false }) {
  const rw = !guests && access === 'rw';
  const who = Object.entries(people).filter(([, v]) => v === 'ro' || v === 'rw').map(([k, v]) => `${k}:${guests ? 'ro' : v}`);
  return ['set', name, path, rw ? 'rw' : 'ro', who.join(','), guests ? '1' : '0'].join('\n');
}

// the addresses other computers open: Windows by number (its Network window doesn't list this computer), the others by name
export function addresses(ips, hostname) {
  const host = String(hostname || '').split('.')[0];
  return { windows: (ips || []).map((ip) => `\\\\${ip}`), others: host ? [`smb://${host}.local`] : (ips || []).map((ip) => `smb://${ip}`) };
}

// the other people of this computer who can be let in: accounts of people, not oneself
export const others = (users, self) => (users || []).filter((u) => u && u.name !== self && u.uid >= 1000 && u.uid < 60000);

// Is it on and waiting for a network where it was turned on? net is what lord-sharenet sees (lord.fileshare.status().net):
// { here, networks: [{ wifi, name, state, id }] }. null: not paused. Otherwise what the page and the notice say: the name of
// the network that keeps it (the first one that isn't known; '' for a cable or a name that can't be shown), whether turning
// it on there can work (a Wi-Fi without a password, or a network whose router hasn't been seen, can't be recognised later),
// and ids: which networks those are, for the request that approves them (onArg)
export function pausedBy(live) {
  if (!live?.on || !live.net || live.net.here || !Array.isArray(live.net.networks)) return null;
  const not = live.net.networks.filter((n) => n.state !== 'known');
  if (!not.length) return null;                            // no network at all, or it is about to start
  const by = not.find((n) => n.state === 'open') || not[0];
  return { name: by.name || '', can: not.every((n) => n.state === 'new' && !!n.id), ids: not.map((n) => n.id).filter(Boolean),
    key: not.map((n) => n.id || `${n.wifi ? 'w' : 'e'}:${n.name}`).sort().join('|') };
}
// "Share here too": the networks that were on the screen go with it, and root refuses any other
export const onArg = (paused) => ['on', ...paused.ids].join('\n');

export const tidyPath = (path, home) => (home && (path === home || String(path).startsWith(`${home}/`)) ? `~${path.slice(home.length)}` : path);
