// fileshare_model_test.mjs — Settings → Sharing → Folder sharing's logic (sdk/filesharemodel.js; docs/FOLDER-SHARING.md):
// what root's answer says, what is still missing before sharing can be on, names, arguments, addresses; and that the page,
// the native and the actions stay the person's only.   (cd server && node tests/fileshare_model_test.mjs)
import fs from 'node:fs';
import * as M from '../../sdk/filesharemodel.js';
import { settingsPageNever, settingsPageDeny } from '../../sdk/handsdeny.js';

let ok = 0, bad = 0;
const eq = (what, got, want) => { if (JSON.stringify(got) === JSON.stringify(want)) ok += 1; else { bad += 1; console.log(`FAIL ${what}\n   wanted ${JSON.stringify(want)}\n   got    ${JSON.stringify(got)}`); } };
const yes = (what, v) => eq(what, !!v, true);

// ---- root's answer
const lines = [
  'fileshare {"installed":true,"on":true,"active":true,"broken":false,"devices":"recent","passwords":["ana"]}',
  'share {"name":"Photos","owner":"ana","mine":true,"access":"rw","guests":false,"state":"ok","path":"/home/ana/Photos","people":{"bob":"ro","carla":"xx"}}',
  'share {"name":"Work","owner":"bob","mine":false,"access":"ro","guests":true,"state":"moved"}',
];
const s = M.parseStatus(lines);
eq('the service', [s.known, s.installed, s.on, s.active, s.broken, s.devices, s.passwords], [true, true, true, true, false, 'recent', ['ana']]);
eq('mine', s.shares[0], { name: 'Photos', owner: 'ana', mine: true, access: 'rw', guests: false, state: 'ok', path: '/home/ana/Photos', people: { bob: 'ro', carla: 'ro' } });
eq('somebody else\'s has no path', [s.shares[1].path, s.shares[1].state, s.shares[1].guests], ['', 'moved', true]);
eq('nothing said', M.parseStatus([]).known, false);
eq('lines that are something else', M.parseStatus(['', 'x', 'fileshare {', 'share null', 'share {"name":3}', 'Created symlink /etc/x']), { ...M.EMPTY });

// ---- what is missing, in the order it is asked
const st = (o) => ({ ...M.EMPTY, installed: true, ...o });
const mine = { name: 'P', owner: 'ana', mine: true }, his = { name: 'W', owner: 'bob', mine: false };
eq('Samba first', M.missing(M.EMPTY, 'ana'), 'install');
eq('then a folder', M.missing(st({}), 'ana'), 'folder');
eq('then her password', M.missing(st({ shares: [mine] }), 'ana'), 'password');
eq('somebody else\'s password is not hers', M.missing(st({ shares: [mine, his], passwords: ['bob'] }), 'ana'), 'password');
eq('ready', M.missing(st({ shares: [mine], passwords: ['ana'] }), 'ana'), null);
eq('only bob shares, and has one', M.missing(st({ shares: [his], passwords: ['bob'] }), 'ana'), null);
eq('only bob shares, and has none', M.missing(st({ shares: [his] }), 'ana'), 'password');

// ---- names: the same rule as root's (server/src/share/shconf.c sh_name_ok)
for (const n of ['Photos', 'My Photos', 'Fotos de España', '写真', 'صور', 'तस्वीरें', 'x.y', 'a_b-c', '_x', '1'.repeat(32)]) yes(`good name ${n}`, M.nameOk(n));
for (const n of ['', ' a', 'a ', '.a', 'a.', '-a', 'a/b', 'a[b', 'a]b', 'a=b', 'a%u', 'a;b', 'a\nb', 'a$', 'Global', 'homes', 'printers', '1'.repeat(33), 'a‮b', 'a​b']) eq(`bad name ${JSON.stringify(n)}`, M.nameOk(n), false);
eq('a folder\'s own name', M.nameFor('/home/ana/Fotos: 2026 [mar]'), 'Fotos 2026 mar');
eq('taken', M.nameFor('/home/ana/Photos', ['PHOTOS', 'Photos 2']), 'Photos 3');
eq('hidden, or nothing left of it', [M.nameFor('/home/ana/...'), M.nameFor('/x/@@@')], ['Folder', 'Folder']);
eq('a reserved one', M.nameFor('/home/ana/homes'), 'Folder homes');
yes('a long one, taken', M.nameOk(M.nameFor(`/a/${'ñ'.repeat(80)}`, ['ñ'.repeat(32)])));
for (const p of ['/a/x‮y', '/a/ b ', '/a/-x-', '/a/…', '/a/100% real; yes=no', '/a/.config']) yes(`always one root takes: ${p}`, M.nameOk(M.nameFor(p)));

// ---- the request
eq('folder', M.folderArg({ name: 'P', path: '/home/ana/P', access: 'rw', people: { bob: 'ro', carla: 'rw', dan: 'no' } }), 'set\nP\n/home/ana/P\nrw\nbob:ro,carla:rw\n0');
eq('nobody else', M.folderArg({ name: 'P', path: '/p', access: 'ro' }), 'set\nP\n/p\nro\n\n0');
eq('guests: nobody writes', M.folderArg({ name: 'P', path: '/p', access: 'rw', people: { bob: 'rw' }, guests: true }), 'set\nP\n/p\nro\nbob:ro\n1');

// ---- addresses, people, paths
eq('addresses', M.addresses(['192.168.1.20'], 'lordos-pc.lan'), { windows: ['\\\\192.168.1.20'], others: ['smb://lordos-pc.local'] });
eq('without a name', M.addresses(['10.0.0.2'], '').others, ['smb://10.0.0.2']);
eq('people', M.others([{ name: 'ana', uid: 1000 }, { name: 'bob', uid: 1001 }, { name: 'nobody', uid: 65534 }, { name: 'x', uid: 999 }], 'ana').map((u) => u.name), ['bob']);
eq('paths', [M.tidyPath('/home/ana/P', '/home/ana'), M.tidyPath('/home/anabel/P', '/home/ana'), M.tidyPath('/x', '')], ['~/P', '/home/anabel/P', '/x']);

// ---- paused on another network
const net = (here, ...n) => ({ on: true, net: { here, networks: n } });
const ID = (c) => c.repeat(32);
const cafe = { wifi: true, name: 'Cafe', state: 'open', id: '' }, home = { wifi: true, name: 'Home', state: 'known', id: ID('a') }, cable = { wifi: false, name: '', state: 'new', id: ID('b') };
eq('at home', M.pausedBy(net(true, home)), null);
eq('off, or nothing looked yet', [M.pausedBy({ on: false, net: net(false, cable).net }), M.pausedBy({ on: true, net: null }), M.pausedBy(null)], [null, null, null]);
eq('no network at all', M.pausedBy(net(false)), null);
eq('known, about to start', M.pausedBy(net(false, home)), null);
eq('a cable elsewhere', M.pausedBy(net(false, cable)), { name: '', can: true, ids: [ID('b')], key: ID('b') });
eq('a new Wi-Fi', M.pausedBy(net(false, { wifi: true, name: 'Work', state: 'new', id: ID('c') })), { name: 'Work', can: true, ids: [ID('c')], key: ID('c') });
eq('an open one can\'t be shared on', M.pausedBy(net(false, cafe)), { name: 'Cafe', can: false, ids: [], key: 'w:Cafe' });
eq('home by cable and an open one', M.pausedBy(net(false, { ...home }, cafe)), { name: 'Cafe', can: false, ids: [], key: 'w:Cafe' });
eq('a new one and one without a router', M.pausedBy(net(false, cable, { wifi: false, name: '', state: 'router', id: '' })).can, false);

eq('two cables are two networks', M.pausedBy(net(false, cable)).key === M.pausedBy(net(false, { ...cable, id: ID('d') })).key, false);
eq('Share here too says which', M.onArg(M.pausedBy(net(false, home, cable, { wifi: true, name: 'W', state: 'new', id: ID('c') }))), `on\n${ID('b')}\n${ID('c')}`);

// ---- the notice: a click on it only opens the page; the button says yes to the network it was made for, also when it is old
{
  const text = fs.readFileSync(new URL('../../sdk/fileshare.js', import.meta.url), 'utf8').replace(/^import .*$/gm, '').replace(/^export /gm, '');
  const asked = [], shown = [], opened = [];
  let live = null, tick = null;
  const make = new Function('admin', 'errorText', 'statusText', 't', 'notify', 'wm', 'onArg', 'parseStatus', 'pausedBy', 'lord', 'setInterval', `${text}; return { fileshare, startFileshareNotice };`);
  make({ available: () => true, run: (a, arg) => { asked.push([a, arg]); return Promise.resolve('ok'); }, sent: () => null }, (e) => e, (x) => x, (k, v) => (v ? `${k}(${v.name})` : k), (n) => shown.push(n),
    { open: (...a) => opened.push(a) }, M.onArg, M.parseStatus, M.pausedBy, { fileshare: { status: () => live }, system: { info: () => ({ admin: true }) } }, (f) => { tick = f; }).startFileshareNotice();
  live = { ...net(false, { wifi: true, name: 'Hotel', state: 'new', id: ID('e') }), installed: true };
  tick(); tick();
  eq('one notice, naming the network', [shown.length, shown[0]?.body], [1, 'settings.sharing.fs.pausedOn(Hotel)']);
  shown[0].defaultAction?.run();
  eq('a click on it opens the page and asks for nothing', [asked, opened], [[], [['settings', { args: { section: 'sharing', page: 'folders' } }]]]);
  yes('the click is not the button', shown[0].defaultAction && !shown[0].actions.includes(shown[0].defaultAction));
  live = { ...net(false, { wifi: true, name: 'Airport', state: 'new', id: ID('f') }), installed: true };
  shown[0].actions[0].run();
  eq('the button of an old notice carries the network of then', asked, [['fileshare-set', `on\n${ID('e')}`]]);
}
yes('and so does the page\'s button', /onClick=\{\(\) => act\(\(\) => admin\.run\('fileshare-set', FS\.onArg\(paused\)\)\)\}/.test(fs.readFileSync(new URL('../../apps/settings/FolderSharing.jsx', import.meta.url), 'utf8')));

// ---- the person's only: no agent at any level, no isolated app
const src = (p) => fs.readFileSync(new URL(`../../${p}`, import.meta.url), 'utf8');
yes('the page is never open to an agent', settingsPageNever('sharing') && settingsPageDeny('sharing') === 'never');
yes('the native is refused to an agent\'s input', /\n\s+"fileshare\."/.test(src('server/src/hands/hands.c')));
eq('no fileshare action in the ones an agent may set off', /"fileshare-/.test(src('server/src/hands/hands.c')), false);
for (const f of ['server/src/sec/brokersrv.c', 'server/src/ui/js_broker.c', 'server/src/sec/broker.h', 'runtime/app-host.js']) eq(`no broker verb (${f})`, /fileshare/i.test(src(f)), false);
const table = src('server/src/share/fileshare_admin.h');
eq('every action needs an administrator', /A_ANYONE \}|A_FORK \| A_ANYONE/.test(table.slice(table.indexOf('#define FILESHARE_ADMIN_ACTIONS'))), false);
eq('the actions', [...table.matchAll(/\{ "(fileshare-[a-z]+)"/g)].map((m) => m[1]), ['fileshare-prepare', 'fileshare-set', 'fileshare-folder', 'fileshare-password', 'fileshare-devices', 'fileshare-status', 'fileshare-remove']);
const code = src('server/src/share/fileshare_admin.c');
eq('the programs', [...new Set([...code.matchAll(/"(\/usr\/s?bin\/[a-z]+)"/g)].map((m) => m[1]))].sort(), ['/usr/bin/pdbedit', '/usr/bin/systemctl', '/usr/bin/testparm', '/usr/sbin/smbd']);
eq('smbd is only looked for, never run', /\{ SMBD\b/.test(code), false);

// ---- Passwords' vault and safes
const page = src('apps/settings/FolderSharing.jsx');
const errors = JSON.parse(src('assets/locales/en/errors.json'));
for (const k of [...page.match(/const WHY = \{([^}]*)\}/)[1].matchAll(/'(\w+)'/g)].map((m) => m[1])) yes(`there is a text for ${k}`, errors[`fileshare.${k}`]);
yes('the vault is not put in a folder other computers have open', /static int vault_shared\(const char \*dir\) \{[^\n]*if \(sh_dir_served\(dir\)\) return 1;/.test(src('server/src/ui/js_vm.c')) && /vplace_set_shared\(vault_shared\)/.test(src('server/src/ui/js_vm.c')));

// ---- what LordOS trusts and the person keeps where they like isn't put where other computers write (share/shserved.h)
const backup = src('server/src/backup/backup.c');
yes('Backups asks when the folder is chosen and before every copy', /if \(bk_dest_shared\(r\)\)/.test(backup) && /if \(bk_dest_shared\(d->path\)\)/.test(backup));
const body = (name) => backup.slice(backup.indexOf(name), backup.indexOf('\n}\n', backup.indexOf(name)));
{
  const copy = body('static void do_snapshot(Dest *d, long asked)');
  yes('right before the copy', copy.indexOf('if (bk_dest_shared(d->path))') > 0 && copy.indexOf('if (bk_dest_shared(d->path))') < copy.indexOf('bk_snapshot('));
}
// (when it begins, on the backup thread: when it is asked for, the interface's thread reads no disk)
yes('and before every restore, when it begins',
  body('static void do_restore(void)').indexOf('bk_dest_shared(d->path) ? "fileshare.placeShared"') > 0 && body('static void do_restore(void)').indexOf('bk_dest_shared(d->path)') < body('static void do_restore(void)').indexOf('bk_restore_list('));
yes('Databases asks at every connection', /sql_open_ca\(paths\[i\], &e\)/.test(src('server/src/sql/sqlc.c')));
yes('the folder of the backups has one name', /BK_DIRNAME "LordOS-Backups"/.test(src('server/src/backup/engine.h')) && /"\/LordOS-Backups"/.test(src('server/src/share/shfolder.c')));

console.log(`fileshare model: ${ok} checks passed, ${bad} failed`);
process.exit(bad ? 1 : 0);
