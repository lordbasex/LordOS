// Cloud without a screen (docs/CLOUD.md): the status glyphs, the space math, the provider sheet, the context menu,
// Files' sidebar, the menu bar item, notifications, the dev mock's shape against section 17, the glyph pixels, the
// file dialog's Cloud places and that every text the model names is in the catalogs.
// node server/tests/cloud_model_test.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import * as M from '../../sdk/cloudmodel.js';
import { glyphPixels, ringPixels, GLYPH_KINDS, glyphCacheSize } from '../../sdk/cloudglyphs.js';
import { cloudPlaces, cloudRoot, pathCrumbs } from '../../sdk/filepickermodel.js';
import { installCloudMock } from '../../sdk/cloudmock.js';
import { runCheck, buildReport, issueUrl, checkFolder, randomBytes, hashBytes, aboutFields, checkWorks, CHECK_STEPS, CHECK_SIZE, ISSUE_URL_MAX, encodeQuery, SKIP_NOTES } from '../../sdk/cloudcheck.js';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
let ok = 0;
const eq = (name, a, b) => { if (JSON.stringify(a) !== JSON.stringify(b)) { console.log(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); process.exitCode = 1; } else ok++; };
const near = (name, a, b, e = 1e-9) => eq(name, Math.abs(a - b) <= e, true);
const fmt = (n) => `${Math.round(n / 1e9)} GB`;
const H = '/home/ana';
const acc = (id, name, extra = {}) => ({ id, name, kind: 'webdav', provider: 'WebDAV', mount: `${H}/Cloud/${name}`, state: 'ok', about: null, cacheBytes: 0, keptBytes: 0,
  up: { files: 0, bytes: 0, done: 0 }, down: { files: 0, bytes: 0, done: 0 }, kept: [], linksSupported: true, ...extra });

// ---- status → glyph ----
eq('every status draws', M.STATUSES.map((s) => M.statusGlyph({ st: s }).kind), M.STATUSES);
eq('unknown draws nothing', [M.statusGlyph(null), M.statusGlyph({ st: 'weird' }), M.statusGlyph({})], [null, null, null]);
eq('pct only while moving', [M.statusGlyph({ st: 'down', pct: 0.4 }).pct, M.statusGlyph({ st: 'here', pct: 0.4 }).pct], [0.4, null]);
eq('pct in percent too, clamped', [M.statusGlyph({ st: 'up', pct: 64 }).pct, M.statusGlyph({ st: 'up', pct: -3 }).pct, M.statusGlyph({ st: 'up', pct: 1 }).pct], [0.64, 0, 1]);
eq('labels', M.statusGlyph({ st: 'kept' }).key, 'cloud.status.kept');
{
  const prev = { '/a': { st: 'cloud' }, '/b': { st: 'here' }, '/c': { st: 'up' } };
  const next = M.mergeStatus(prev, { '/a': { st: 'down', pct: 0.1 }, '/z': { st: 'kept' } }, ['/a', '/b']);
  eq('merge: asked replaces, missing goes, others stay, unasked ignored', next, { '/a': { st: 'down', pct: 0.1 }, '/c': { st: 'up' } });
  eq('merge drops junk', M.mergeStatus({}, { '/a': { st: 'nope' } }, ['/a']), {});
}
{
  const accs = [acc('1', 'Work'), acc('2', 'Personal')];
  eq('ask only cloud paths', M.pathsToAsk([`${H}/Cloud/Work/a`, `${H}/Documents/b`, `${H}/Cloud/Personal`, `${H}/Cloud/Workshop/x`], accs), [`${H}/Cloud/Work/a`, `${H}/Cloud/Personal`]);
  eq('ask at most n', M.pathsToAsk(Array.from({ length: 10 }, (_, i) => `${H}/Cloud/Work/${i}`), accs, 3).length, 3);
  eq('account of', [M.accountOf(`${H}/Cloud/Work/x/y`, accs)?.id, M.accountOf(`${H}/Cloud/Workshop`, accs), M.accountOf(`${H}/Cloud/Work`, accs)?.id], ['1', null, '1']);
  eq('rel path', [M.relPath(`${H}/Cloud/Work/Projects/2026/a.pdf`, accs[0]), M.relPath(`${H}/Cloud/Work`, accs[0])], ['Projects/2026/a.pdf', '']);
  eq('where line', [M.whereLine(`${H}/Cloud/Work/Projects/a.pdf`, accs[0]), M.whereLine(`${H}/Cloud/Work/Projects/2026`, accs[0], '·', false)], ['Work › Projects', 'Work · Projects · 2026']);
  eq('account colors in order, then around', [M.accountColor(accs, '1'), M.accountColor(accs, '2')], ['#0a84ff', '#bf5af2']);
  eq('cloud volume', [M.isCloudVolume({ fs: 'fuse.rclone', path: `${H}/Cloud/Work` }, H), M.isCloudVolume({ fs: 'fuse.rclone', path: `${H}/.local/share/lordos/remote/x` }, H), M.isCloudVolume({ fs: 'ext4', path: `${H}/Cloud/W` }, H)], [true, false, false]);
}

// ---- space ----
{
  eq('no about', M.usage(null), null);
  const u = M.usage({ total: 1e12, used: 540e9, free: 460e9, trashed: 20e9, other: 30e9 });
  eq('usage', [u.used, u.total, u.free, u.pct, u.trashed, u.other], [540e9, 1e12, 460e9, 0.54, 20e9, 30e9]);
  eq('total from used + free', M.usage({ used: 10, free: 30 }).total, 40);
  eq('no quota', [M.usage({ used: 161e9 }).total, M.usage({ used: 161e9 }).pct, M.usage({}).used], [null, null, 0]);
  eq('over quota clamps', M.usage({ total: 10, used: 12 }).pct, 1);
  eq('full', [M.isFull({ total: 10, used: 10, free: 0 }), M.isFull({ total: 10, used: 9 }), M.isFull({ used: 5 }), M.isFull(null)], [true, false, false, false]);
  const accs = [acc('1', 'Personal', { about: { total: 2e12, used: 612e9 } }), acc('2', 'Work', { about: { total: 1e12, used: 540e9 } }),
    acc('3', 'Photos', { about: { used: 161e9 } }), acc('4', 'NAS', { about: { total: 300e9, used: 7.4e9 } }), acc('5', 'New', { about: null })];
  const bar = M.allAccountsBar(accs);
  eq('all accounts: used; no total while one has no quota (U4); its used still on the scale', [bar.used, bar.total, bar.scale], [612e9 + 540e9 + 161e9 + 7.4e9, null, 2e12 + 1e12 + 161e9 + 300e9]);
  eq('all accounts with a quota: a total', M.allAccountsBar([acc('1', 'A', { about: { total: 10, used: 4 } }), acc('2', 'B', { about: { total: 20, used: 1 } })]).total, 30);
  eq('one measured account: used, never "of" itself', M.allAccountsBar([acc('1', 'A', { about: { used: 5.7e6, measuredAt: 1.7e12 } })]).total, null);
  eq('segments skip unknown', bar.segs.map((s) => s.id), ['1', '2', '3', '4']);
  near('segment share', bar.segs[0].pct, 612e9 / 3.461e12);
  eq('segments fit', bar.segs.reduce((s, x) => s + x.pct, 0) <= 1, true);
  const parts = M.ringParts({ total: 1e12, used: 540e9, trashed: 20e9, other: 30e9 }, '#bf5af2');
  eq('ring parts', parts.map((p) => [p.key, p.bytes, p.color]), [['files', 490e9, '#bf5af2'], ['other', 30e9, '#5e5ce6'], ['trash', 20e9, '#8e8e96']]);
  near('ring adds to used share', parts.reduce((s, p) => s + p.frac, 0), 0.54);
  eq('ring needs a total', M.ringParts({ used: 5 }, '#000'), null);
  eq('ring with trash over used', M.ringParts({ total: 100, used: 10, trashed: 50 }, '#000').map((p) => [p.key, p.bytes]), [['trash', 10]]);
  eq('space lines', [M.spaceLine({ total: 1e12, used: 540e9 }, fmt), M.spaceLine({ used: 161e9 }, fmt), M.spaceLine(null, fmt).key],
    [{ key: 'cloud.space.usedOf', vars: { used: '540 GB', total: '1000 GB' } }, { key: 'cloud.space.usedOnly', vars: { used: '161 GB' } }, 'cloud.space.unknown']);
}

// ---- state lines and transfers ----
{
  eq('ok', M.stateLine(acc('1', 'A')).key, 'cloud.state.ok');
  eq('uploading', M.stateLine(acc('1', 'A', { state: 'syncing', up: { files: 1, bytes: 100, done: 40, name: 'Budget 2027.ods' } })), { key: 'cloud.state.uploading', vars: { name: 'Budget 2027.ods', pct: 40 }, tone: 'busy' });
  eq('syncing count', M.stateLine(acc('1', 'A', { state: 'syncing', up: { files: 2 }, down: { files: 1 } })).vars.count, 3);
  eq('waiting', [M.stateLine(acc('1', 'A', { state: 'offline', up: { files: 4 } })).key, M.stateLine(acc('1', 'A', { state: 'paused' })).key], ['cloud.state.offlineWaiting', 'cloud.state.paused']);
  // #297: paused by the battery says so, with or without changes waiting; Pause and Pause All stay "Paused"
  eq('paused on battery', [M.stateLine(acc('1', 'A', { state: 'paused', pausedBy: 'battery' })).key, M.stateLine(acc('1', 'A', { state: 'paused', pausedBy: 'battery', up: { files: 2 } })).key],
    ['cloud.state.pausedBattery', 'cloud.state.pausedBatteryWaiting']);
  eq('paused by the person', [M.stateLine(acc('1', 'A', { state: 'paused', pausedBy: 'all' })).key, M.stateLine(acc('1', 'A', { state: 'paused', pausedBy: 'self' })).key], ['cloud.state.paused', 'cloud.state.paused']);
  eq('signin warns', M.stateLine(acc('1', 'A', { state: 'signin' })).tone, 'warn');
  const accs = [acc('1', 'A', { up: { files: 1 }, down: { files: 2 } }), acc('2', 'B', { up: { files: 3 } })];
  eq('transfers', [M.transfers(accs), M.transfers(accs, '2'), M.transfers([])], [{ down: 2, up: 4 }, { down: 0, up: 3 }, { down: 0, up: 0 }]);
}

// ---- the provider sheet ----
{
  const P = (kind, label, group, hint = '') => ({ kind, label, group, hint, fields: [] });
  const list = [P('dropbox', 'Dropbox', 'oauth'), P('box', 'Box', 'oauth'), P('pcloud', 'pCloud', 'oauth'), P('yandex', 'Yandex Disk', 'oauth'), P('zoho', 'Zoho WorkDrive', 'oauth', 'Business'),
    P('hidrive', 'HiDrive', 'oauth'), P('jotta', 'Jottacloud', 'oauth'), P('webdav', 'WebDAV', 'server', 'Nextcloud, ownCloud…'), P('sftp', 'SFTP', 'server'), P('smb', 'SMB', 'server'),
    P('crypt', 'Encrypted folder', 'crypt'), P('s3', 'S3', 'object'), P('b2', 'Backblaze B2', 'object'), P('swift', 'Swift', 'object')];
  const g = M.groupProviders(list);
  eq('groups in order', g.map((x) => x.group), ['oauth', 'server', 'object']);
  eq('short list and More…', [g[0].items.length, g[0].more], [5, 2]);
  eq('servers all fit', [g[1].items.map((p) => p.kind), g[1].more], [['webdav', 'sftp', 'smb'], 0]);
  eq('object storage: one more than fits shows, no "1 more" tile; the encrypted folder last', [g[2].items.map((p) => p.kind), g[2].more], [['s3', 'b2', 'swift', 'crypt'], 0]);
  const more = M.groupProviders([...list, P('minio', 'MinIO', 'object'), P('wasabi', 'Wasabi', 'object')]);
  eq('object storage: two, the encrypted folder, then More…', [more[2].items.map((p) => p.kind), more[2].more], [['s3', 'b2', 'crypt'], 3]);
  eq('expanded', M.groupProviders(list, '', ['oauth'])[0].items.length, 7);
  eq('search label', M.groupProviders(list, 'drive').flatMap((x) => x.items.map((p) => p.kind)), ['zoho', 'hidrive']);
  eq('search hint, accents folded', M.groupProviders(list, 'NEXTCLOUD').flatMap((x) => x.items.map((p) => p.kind)), ['webdav']);
  eq('search kind', M.groupProviders(list, 'b2').flatMap((x) => x.items.map((p) => p.kind)), ['b2']);
  eq('no match', M.groupProviders(list, 'zzz'), []);
  eq('marks', [M.providerMark('S3'), M.providerMark('Backblaze B2'), M.providerMark('pCloud'), M.providerMark('')], ['S3', 'B2', 'p', '?']);
  eq('crypt color', M.providerColor({ group: 'crypt', kind: 'crypt' }), '#3a3a42');
  eq('stable color', M.providerColor({ kind: 'webdav' }) === M.providerColor({ kind: 'webdav' }), true);
}

// ---- names and credentials ----
{
  const accs = [acc('1', 'Work')];
  eq('names', ['', ' ', 'work', 'Wo/rk', '.hidden', 'a'.repeat(41), 'Personal', 'Work'].map((n) => M.nameProblem(n, accs)), ['empty', 'empty', 'taken', 'chars', 'chars', 'long', null, 'taken']);
  eq('renaming itself', M.nameProblem('Work', accs, '1'), null);
  const p = { fields: [{ name: 'url', required: true }, { name: 'vendor', default: 'nextcloud' }, { name: 'pass', secret: true, required: true }] };
  eq('defaults', M.formValues(p), { url: '', vendor: 'nextcloud', pass: '' });
  eq('keeps typed', M.formValues(p, { url: 'https://x' }).url, 'https://x');
  eq('missing', [M.missingField(p, { url: ' ', pass: 'x' }), M.missingField(p, { url: 'u', pass: '' }), M.missingField(p, { url: 'u', pass: 'p' })], ['url', 'pass', null]);
  eq('clean: only its fields, no control characters, no empties', M.cleanFields(p, { url: 'https://x\n', vendor: '', pass: 'p\u0000w', evil: 'x' }), { url: 'https://x', pass: 'pw' });
}

// ---- sign-in, links ----
{
  const T = 1.7e12;
  eq('countdown', [M.countdown(T + 271e3, T), M.countdown(T - 5, T), M.countdown(1700000300, 1700000000 * 1000)], ['4:31', '0:00', '5:00']);
  eq('expiry choices', M.EXPIRY, ['1d', '7d', '30d', 'never']);
  eq('default expiry is a choice', M.EXPIRY.includes(M.DEFAULT_EXPIRY), true);
  const d = (x) => x.toISOString().slice(0, 10);
  eq('expiry lines (seconds or ms)', [M.expiryLine({ expires: 0 }, d).key, M.expiryLine({ expires: 1794614400 }, d), M.expiryLine({ expires: 1794614400000 }, d).vars.date],
    ['cloud.link.never', { key: 'cloud.link.expires', vars: { date: d(new Date(1794614400000)) } }, d(new Date(1794614400000))]);
  eq('link of', M.linkOf([{ path: '/a', url: 'u' }], '/a').url, 'u');
}

// ---- the context menu ----
{
  const ids = (l) => l.map((x) => (x === 'sep' ? '|' : x.id + (x.checked ? '+' : '') + (x.disabled ? '-' : ''))).join(' ');
  eq('a file in the cloud, links', ids(M.cloudMenu([{ st: 'cloud' }], { single: true, linksSupported: true, website: true })), 'keep free- | copyLink shareLink openWebsite');
  eq('a folder: Free Up Space is offered', ids(M.cloudMenu([{ st: 'cloud', dir: true }], { single: true })), 'keep free');
  eq('kept: checked (a click stops keeping)', ids(M.cloudMenu([{ st: 'kept' }, { st: 'kept' }], {})), 'keep+ free');
  eq('mixed', ids(M.cloudMenu([{ st: 'kept' }, { st: 'here' }], {})), 'keep free');
  eq('shared adds Stop Sharing', ids(M.cloudMenu([{ st: 'here' }], { single: true, linksSupported: true, shared: true })), 'keep free | copyLink shareLink stopSharing');
  eq('no public links: only the website', ids(M.cloudMenu([{ st: 'here' }], { single: true, linksSupported: false, website: true })), 'keep free | openWebsite');
  eq('many: no link items', ids(M.cloudMenu([{ st: 'here' }, { st: 'cloud' }], { single: false, linksSupported: true, website: true })), 'keep free');
  eq('unknown status counts as not kept', ids(M.cloudMenu([{}], {})), 'keep free');
  eq('nothing selected', M.cloudMenu([], {}), []);
  // kept is the account's own list, not the status: something in a kept folder going up or down leaves it checked
  eq('kept while it goes up or comes down: still checked', [ids(M.cloudMenu([{ st: 'up', dir: true, kept: true }], {})), ids(M.cloudMenu([{ st: 'down', kept: true }], {})), ids(M.cloudMenu([{ st: 'error', kept: true }], {}))], ['keep+ free', 'keep+ free', 'keep+ free']);
  eq('not kept, whatever moves', ids(M.cloudMenu([{ st: 'up', kept: false }, { st: 'up', kept: true }], {})), 'keep free');
  const k = acc('1', 'Drive', { kept: [`${H}/Cloud/Drive/Work`, `${H}/Cloud/Drive/Work/2026`] }), W = `${H}/Cloud/Drive/Work`;
  eq('isKept: itself, through a folder above, and not by a name that starts the same', [W, `${W}/a.txt`, `${W}/2026/x`, `${W}er/a`, `${H}/Cloud/Drive`].map((p) => M.isKept(k, p)), [true, true, true, false, false]);
  eq('keptAbove: the folders that go on keeping it, outermost first', [M.keptAbove(k, [`${W}/2026/x`]), M.keptAbove(k, [`${W}/2026`]), M.keptAbove(k, [W]), M.keptAbove(k, [`${H}/Cloud/Drive/other`]), M.keptAbove(null, [W])],
    [[W, `${W}/2026`], [W], [], [], []]);
}

// ---- Files' sidebar ----
{
  eq('sections', [M.sideSections([]), M.sideSections([acc('1', 'A')])], [['favorites', 'locations', 'tags'], ['favorites', 'cloud', 'locations', 'tags']]);
  eq('cloud between Favorites and Locations', M.SIDE_SECTIONS.indexOf('cloud') === M.SIDE_SECTIONS.indexOf('favorites') + 1 && M.SIDE_SECTIONS.indexOf('locations') === M.SIDE_SECTIONS.indexOf('cloud') + 1, true);
  const accs = [acc('1', 'Personal', { about: { total: 100, used: 31 } }), acc('2', 'Work', { state: 'syncing' }), acc('3', 'NAS', { state: 'signin', about: { total: 10, used: 1 } }), acc('4', 'Off', { state: 'offline' })];
  const items = M.cloudSideItems(accs, ['2']);
  eq('rows, by name (#86)', items.map((i) => [i.name, i.pct, i.alert, i.dim]), [['NAS', 0.1, true, true], ['Off', null, false, true], ['Personal', 0.31, false, false]]);
  eq('row path and color: the color of the order they were added in', [items[2].path, items[2].color, items[0].color], [`${H}/Cloud/Personal`, '#0a84ff', '#ff9f0a']);
  // #86: by name whatever the order they were added in, case and accents aside, numbers by value, ties by id
  const names = (list) => M.sortAccounts(list).map((a) => a.name);
  eq('#86 sort', names([acc('1', 'pCloud Work'), acc('2', 'Drive 10'), acc('3', 'drive 2'), acc('4', 'Équipe'), acc('5', 'Box'), acc('6', 'OneDrive - Perso'), acc('7', 'eté')]),
    ['Box', 'drive 2', 'Drive 10', 'Équipe', 'eté', 'OneDrive - Perso', 'pCloud Work']);
  eq('#86 sort: equal names by id, input untouched', [M.sortAccounts([acc('b', 'Same'), acc('a', 'same')]).map((a) => a.id), names([]), names(null)], [['a', 'b'], [], []]);
  const input = [acc('1', 'Zeta'), acc('2', 'Alpha')];
  M.sortAccounts(input);
  eq('#86 sort: a copy', input.map((a) => a.name), ['Zeta', 'Alpha']);
  eq('#86 compareNames', [M.compareNames('a', 'B'), M.compareNames('File 9', 'file 09'), M.compareNames('x', 'x 1'), M.compareNames('Ä', 'a')], [-1, -1, -1, 0]);
}

// ---- the menu bar item ----
{
  const st = (accounts) => ({ accounts });
  eq('idle', M.menuGlyph(st([acc('1', 'A')])), { arrow: null, badge: null });
  eq('uploading', M.menuGlyph(st([acc('1', 'A', { state: 'syncing', up: { files: 2 }, down: { files: 1 } })])).arrow, 'up');
  eq('downloading', M.menuGlyph(st([acc('1', 'A', { state: 'syncing', down: { files: 1 } })])).arrow, 'down');
  eq('needs you', M.menuGlyph(st([acc('1', 'A', { state: 'signin' })])).badge, '!');
  eq('full with waiting', M.menuGlyph(st([acc('1', 'A', { about: { total: 1, used: 1, free: 0 }, up: { files: 3 } })])).badge, '!');
  eq('waiting changes count', M.menuGlyph(st([acc('1', 'A', { state: 'offline', up: { files: 4 } }), acc('2', 'B', { state: 'paused', up: { files: 1 } })])).badge, 5);
  eq('all paused', [M.allPaused(st([acc('1', 'A', { state: 'paused' })])), M.allPaused(st([acc('1', 'A', { state: 'paused' }), acc('2', 'B')])), M.allPaused(st([]))], [true, false, false]);
  // #71: Pause All on an account in error: lord-server's pauseAll says it took, though the account still shows the error
  eq('all paused by the option', [M.allPaused({ accounts: [acc('1', 'A', { state: 'error' })], options: { pauseAll: true } }),
    M.allPaused({ accounts: [acc('1', 'A', { state: 'error', paused: true }), acc('2', 'B', { state: 'paused' })], options: { pauseAll: false } }),
    M.allPaused({ accounts: [acc('1', 'A', { state: 'error' })], options: { pauseAll: false } }), M.allPaused({ accounts: [], options: { pauseAll: true } })], [true, true, false, false]);
  const now = 1.7e12;
  eq('ago', [M.ago(now - 10e3, now).key, M.ago(now - 60e3, now).vars.count, M.ago(now - 4 * 60e3, now).vars.count, M.ago(now - 3600e3, now).key, M.ago(now - 3 * 864e5, now).vars.count],
    ['cloud.ago.now', 1, 4, 'cloud.ago.h', 3]);
  const accs = [acc('2', 'Work')];
  const rows = M.recentRows([{ path: `${H}/Cloud/Work/Projects/Budget 2027.ods`, account: '2', dir: 'up', at: now }, { path: `${H}/Cloud/Work/x.jpg`, account: '9', dir: 'down', at: now - 7200e3 }], accs, now);
  eq('recent rows', rows.map((r) => [r.name, r.where, r.dir, r.ago.key]), [['Budget 2027.ods', 'Work › Projects', 'up', 'cloud.ago.now'], ['x.jpg', 'Work', 'down', 'cloud.ago.h']]);
  eq('recent at most n', M.recentRows(Array.from({ length: 20 }, (_, i) => ({ path: `/x/${i}`, at: now })), [], now, 5).length, 5);
  // #83: Recent narrowed to the accounts clicked in the panel, one or more; [] is every account
  const two = [acc('2', 'Work'), acc('3', 'Home')];
  const rec = [...Array.from({ length: 8 }, (_, i) => ({ path: `${H}/Cloud/Work/w${i}`, account: '2', dir: 'up', at: now - i })),
    { path: `${H}/Cloud/Home/h0`, account: '3', dir: 'down', at: now - 100 }, { path: `${H}/Cloud/Home/h1`, dir: 'down', at: now - 200 }, { path: '/elsewhere/z', account: '9', at: now - 300 }];
  eq('#83 recent: every account', M.recentRows(rec, two, now).map((r) => r.name), ['w0', 'w1', 'w2', 'w3', 'w4']);
  eq('#83 recent: one account, found by id or by path, still five deep', [M.recentRows(rec, two, now, 5, ['3']).map((r) => r.name), M.recentRows(rec, two, now, 5, ['2']).length], [['h0', 'h1'], 5]);
  eq('#83 recent: two accounts', M.recentRows(rec, two, now, 20, ['3', '2']).map((r) => r.account), [...Array(8).fill('2'), '3', '3']);
  // #244: the panel's "Moving now" rows
  const mv = [acc('2', 'Work', { moving: [{ name: 'a.pdf', pct: 41.7, up: true }, { name: 'b.mp4', pct: 250, up: false }, { name: '', pct: 5 }, { name: 7, pct: 5 }, null] }),
    acc('3', 'Home', { moving: [{ name: 'c.txt', pct: 'x', up: 'yes' }, { name: 'x'.repeat(400), pct: -4, up: true }] }),
    acc('4', 'Off', { disabled: true, moving: [{ name: 'gone.bin', pct: 9, up: true }] }), acc('5', 'Old')];
  eq('#244 moving: every live account, in order, pct whole and clamped, names checked', M.movingRows(mv, [], 10).rows.map((r) => [r.name.length > 20 ? r.name.length : r.name, r.pct, r.dir, r.account]),
    [['a.pdf', 41, 'up', '2'], ['b.mp4', 100, 'down', '2'], ['c.txt', 0, 'down', '3'], [M.MOVING_NAME_MAX, 0, 'up', '3']]);
  eq('#244 moving: capped, with how many more', [M.movingRows(mv, [], 2).rows.length, M.movingRows(mv, [], 2).more], [2, 2]);
  eq('#244 moving: follows the chosen accounts', M.movingRows(mv, ['3']).rows.map((r) => r.name.slice(0, 5)), ['c.txt', 'xxxxx']);
  eq('#244 moving: nothing moving', [M.movingRows([acc('5', 'Old')]), M.movingRows(null)], [{ rows: [], more: 0 }, { rows: [], more: 0 }]);
  eq('#83 recent: an account without recent files', M.recentRows(rec, [...two, acc('4', 'Empty')], now, 5, ['4']), []);
  eq('#83 toggle', [M.toggleOnly([], 'a'), M.toggleOnly(['a'], 'b'), M.toggleOnly(['a', 'b'], 'a'), M.toggleOnly(null, 'a')], [['a'], ['a', 'b'], ['b'], ['a']]);
  eq('#83 an account that is gone drops out', M.liveOnly(['2', 'x'], two), ['2']);
  eq('#83 the row button', [M.panelAction(acc('1', 'A')), M.panelAction(acc('1', 'A', { state: 'syncing' })), M.panelAction(acc('1', 'A', { state: 'paused', paused: true })),
    M.panelAction(acc('1', 'A', { state: 'paused', paused: false })), M.panelAction(acc('1', 'A', { state: 'signin' })), M.panelAction(acc('1', 'A', { state: 'locked' })),
    M.panelAction(acc('1', 'A', { state: 'error', error: 'cloud.keyringLocked' })), M.panelAction(acc('1', 'A', { state: 'error', error: 'cloud.offline' })), M.panelAction(null)],
  ['pause', 'pause', 'resume', null, 'signin', 'unlock', 'unlock', 'pause', null]);
}

// ---- notifications ----
{
  const a = (extra) => acc('1', 'Home NAS', extra);
  const rec = { files: 2, incomplete: 0, bytes: 10, at: 5, path: '/home/u/Recovered Files' };
  eq('recovered files: told', M.newRecovered({ recovered: rec }, 0), rec);
  eq('recovered files: once', M.newRecovered({ recovered: rec }, 5), null);
  eq('their names', [M.recoveredNames({ files: 2, names: ['a.txt', 'b.txt'] }), M.recoveredNames({ files: 5, names: ['a', 'b', 'c'] }), M.recoveredNames({ files: 2 })], ['a.txt, b.txt', 'a, b, c, +2', '+2']);
  eq('nothing recovered', [M.newRecovered({ accounts: [] }, 0), M.newRecovered(null, 0)], [null, null]);
  eq('sign-in expired once', M.transitions({ accounts: [a()] }, { accounts: [a({ state: 'signin' })] }), [{ type: 'signin', id: '1', name: 'Home NAS' }]);
  eq('still expired: quiet', M.transitions({ accounts: [a({ state: 'signin' })] }, { accounts: [a({ state: 'signin' })] }), []);
  const full = { total: 2, used: 2, free: 0 };
  eq('full with changes waiting', M.transitions({ accounts: [a({ about: full })] }, { accounts: [a({ about: full, up: { files: 14 } })] }), [{ type: 'full', id: '1', name: 'Home NAS', waiting: 14 }]);
  eq('full and nothing waiting: quiet', M.transitions({ accounts: [a()] }, { accounts: [a({ about: full })] }), []);
  eq('a new account: quiet', M.transitions({ accounts: [] }, { accounts: [a({ state: 'signin' })] }), []);
  const c = { path: `${H}/Cloud/Home NAS/Proposal v3.odt`, kept: `${H}/Cloud/Home NAS/Proposal v3 (this computer).odt`, account: '1', at: 5 };
  eq('conflict once', M.transitions({ accounts: [a()], conflicts: [] }, { accounts: [a()], conflicts: [c] }).map((e) => [e.type, e.name, e.path]), [['conflict', 'Home NAS', c.path]]);
  eq('conflict seen', M.transitions({ accounts: [a()], conflicts: [c] }, { accounts: [a()], conflicts: [c] }), []);
  eq('first state: quiet', M.transitions(null, { accounts: [a({ state: 'signin' })] }), []);
  eq('conflict name', [M.conflictName('Proposal v3.odt', 'this computer'), M.conflictName('Notes', 'este equipo')], ['Proposal v3 (this computer).odt', 'Notes (este equipo)']);
  eq('rate', M.rateOf([{ at: 0, done: 0 }, { at: 2000, done: 44e6 }], 66e6), { rate: 22e6, left: 1 });
  eq('rate needs movement', [M.rateOf([{ at: 0, done: 5 }], 10), M.rateOf([{ at: 0, done: 5 }, { at: 1000, done: 5 }], 10)], [null, null]);
}

// ---- glyph pixels ----
{
  for (const k of GLYPH_KINDS) {
    const g = glyphPixels(k, 18, '#0a84ff', { pct: 0.5, arrow: 'up' });
    let lit = 0;
    for (let i = 3; i < g.data.length; i += 4) if (g.data[i] > 0) lit++;
    eq(`${k}: 2× and drawn`, [g.width, g.height, g.data.length, lit > 20 && lit < g.width * g.height], [36, 36, 36 * 36 * 4, true]);
  }
  eq('unknown glyph', glyphPixels('nope', 18, '#fff'), null);
  eq('same drawing, same object (no re-upload)', glyphPixels('cloud', 18, '#a4a4ad') === glyphPixels('cloud', 18, '#a4a4ad'), true);
  eq('progress in steps', glyphPixels('down', 18, '#0a84ff', { pct: 0.501 }) === glyphPixels('down', 18, '#0a84ff', { pct: 0.5 }), true);
  const r = ringPixels(14, [{ frac: 0.25, color: '#ff0000' }]);
  const at = (x, y) => Array.from(r.data.slice((y * r.width + x) * 4, (y * r.width + x) * 4 + 4));
  // a filled pie: the top right quarter is the part's color, the bottom left the track's
  eq('ring part from 12 o\'clock clockwise', [at(20, 6).slice(0, 3), at(6, 20).slice(0, 3)], [[255, 0, 0], [0x48, 0x48, 0x4f]]);
  eq('ring corners clear', at(0, 0)[3], 0);
  eq('cache bounded', glyphCacheSize() <= 400, true);
}

// ---- the file dialog's Cloud places and crumbs ----
{
  const accs = [acc('1', 'Work'), acc('2', 'Locked', { state: 'locked' }), acc('3', 'Hidden'), { id: '4', name: 'Odd', mount: '/mnt/x', state: 'ok' }];
  eq('places', cloudPlaces(accs, H, ['3']).map((p) => p.name), ['Work']);
  eq('cloud root', [cloudRoot(`${H}/Cloud/Work/a/b`, H), cloudRoot(`${H}/Cloud`, H), cloudRoot(`${H}/Documents`, H)], [`${H}/Cloud/Work`, null, null]);
  eq('crumbs start at the account', pathCrumbs(`${H}/Cloud/Work/Projects`, H).map((c) => c.label), ['Work', 'Projects']);
  eq('home crumbs unchanged', pathCrumbs(`${H}/Documents/a`, H).map((c) => c.label), ['ana', 'Documents', 'a']);
}

// ---- on and off: an account turned off is out of Files, the dialogs, the menu bar and the notifications ----
{
  const mk = (id, name, o = {}) => ({ id, name, mount: `/home/u/Cloud/${name}`, state: 'ok', up: { files: 0 }, down: { files: 0 }, about: null, kept: [`/home/u/Cloud/${name}`], ...o });
  const on = mk('1', 'Work'), off = mk('2', 'Phone', { state: 'off', disabled: true, offReason: 'signinAtStart', provider: 'Drive X', mounted: false });
  const offUser = mk('3', 'Old', { state: 'off', disabled: true, offReason: '' });
  eq('off: isOff', [M.isOff(on), M.isOff(off), M.isOff({ state: 'off' }), M.isOff(null)], [false, true, true, false]);
  eq('off: liveAccounts keeps the ones on', M.liveAccounts([on, off, offUser, null]).map((a) => a.id), ['1']);
  eq('off: not in Files\' sidebar', M.cloudSideItems([on, off]).map((x) => x.id), ['1']);
  eq('off: no Cloud section when every account is off', M.sideSections([off, offUser]).includes('cloud'), false);
  eq('off: not in the file dialogs', cloudPlaces([on, off], '/home/u').map((x) => x.id), ['1']);
  eq('off: no badge for one that turned itself off', M.menuGlyph({ accounts: [on, off] }), { arrow: null, badge: null });
  eq('off: Pause All looks at the accounts on only', M.allPaused({ accounts: [mk('1', 'A', { state: 'paused', paused: true }), off] }), true);
  eq('off: no panel button', M.panelAction(off), null);
  // turning itself off from a sign-in, or from any state: no notification; on again and asking: the notification
  eq('off: turning off is quiet', M.transitions({ accounts: [mk('2', 'Phone')] }, { accounts: [off] }), []);
  eq('off: from a sign-in, quiet', M.transitions({ accounts: [mk('2', 'Phone', { state: 'signin' })] }, { accounts: [off] }), []);
  eq('off: on and asking again: told', M.transitions({ accounts: [off] }, { accounts: [mk('2', 'Phone', { state: 'signin' })] }), [{ type: 'signin', id: '2', name: 'Phone' }]);
  eq('off: its line', M.stateLine(off, { running: true }).key, 'cloud.state.off');
  eq('off: its line even with the service stopped (rclone may stop when nothing is on)', M.stateLine(off, { running: false }).key, 'cloud.state.off');
  eq('off: waiting to turn off', M.stateLine(mk('1', 'A', { offWaiting: true, state: 'syncing' }), {}).key, 'cloud.state.offWaiting');
  eq('off: the reason, with the provider\'s name as data', M.offLine(off), { key: 'cloud.off.reasonSignin', vars: { provider: 'Drive X' } });
  eq('off: turned off by the person: no reason line', [M.offLine(offUser), M.offLine(on)], [null, null]);
  eq('off: busy, changes waiting', M.busyLine({ error: 'busy', files: 3, open: 1, moving: 0 }), { key: 'cloud.off.busyWaiting', vars: { count: 3 } });
  eq('off: busy, files open', M.busyLine({ error: 'busy', files: 0, open: 2, moving: 0 }), { key: 'cloud.off.busyOpen', vars: { count: 2 } });
  eq('off: busy, transfers', M.busyLine({ error: 'busy', files: 0, open: 0, moving: 1 }), { key: 'cloud.off.busyMoving', vars: {} });
  eq('off: not busy', [M.busyLine({ ok: true }), M.busyLine(null)], [null, null]);
}

// ---- the dev mock answers the shape of section 17 ----
{
  const files = new Map();
  const timers = [];
  globalThis.setInterval = (fn) => { timers.push(fn); return 0; };
  globalThis.setTimeout = (fn) => { timers.push(fn); return 0; };
  globalThis.lord = { fs: { home: () => H, mkdir: (p) => files.set(p, 'dir'), write: (p, d) => files.set(p, d), stat: (p) => { if (!files.has(p)) throw new Error('ENOENT'); return {}; } } };
  let pushed = null;
  globalThis.__lordCloud = (st) => { pushed = st; };
  installCloudMock(H);
  const c = globalThis.lord.cloud;
  const API = ['available', 'state', 'providers', 'beginSignIn', 'openSignInPage', 'cancelSignIn', 'add', 'remove', 'rename', 'refreshAbout', 'websiteUrl',
    'status', 'keep', 'unkeep', 'free', 'link', 'unlink', 'links', 'pause', 'resume', 'setOptions', 'restart', 'showLog', 'answer', 'emptyTrash', 'measure', 'delete'];
  eq('every call of section 17', API.filter((k) => typeof c[k] !== 'function'), []);
  const st = c.state();
  eq('state keys', Object.keys(st).filter((k) => k !== 'conflicts').sort(), ['accounts', 'options', 'recent', 'service', 'signin']);
  eq('service keys', ['running', 'version', 'uptimeS', 'rssKb', 'restarts'].every((k) => k in st.service), true);
  eq('options keys', Object.keys(st.options).sort(), ['autoFree', 'bwDown', 'bwUp', 'freeBelowGb', 'pauseOnBattery', 'pauseOnMetered']);
  const AK = ['id', 'name', 'kind', 'provider', 'mount', 'state', 'about', 'cacheBytes', 'keptBytes', 'up', 'down', 'kept', 'linksSupported'];
  eq('account keys', st.accounts.every((a) => AK.every((k) => k in a)), true);
  eq('account states are known', st.accounts.every((a) => ['ok', 'syncing', 'paused', 'signin', 'offline', 'error', 'locked'].includes(a.state)), true);
  eq('recent shape', st.recent.every((r) => r.path && r.account && ['up', 'down'].includes(r.dir) && r.at), true);
  const provP = c.providers();
  eq('providers: a Promise (17.2)', typeof provP.then, 'function');
  for (const f of timers.splice(0)) f();
  const prov = await provP;
  eq('providers: description and verified', prov.every((p) => typeof p.description === 'string' && typeof p.verified === 'boolean'), true);
  eq('providers shape', prov.every((p) => p.kind && p.label && ['oauth', 'server', 'object', 'crypt'].includes(p.group) && Array.isArray(p.fields)), true);
  eq('fields shape', prov.flatMap((p) => p.fields).every((f) => 'name' in f && 'label' in f && 'secret' in f && 'required' in f && 'default' in f && Array.isArray(f.examples)), true);
  const work = st.accounts.find((a) => a.name === 'Work');
  const s = c.status([`${work.mount}/Projects/Notes.md`, `${work.mount}/Projects/Kickoff recording.mp4`, `${H}/Documents/x`]);
  eq('status shape', [s[`${work.mount}/Projects/Notes.md`].st, s[`${work.mount}/Projects/Kickoff recording.mp4`].st, `${H}/Documents/x` in s], ['error', 'down', false]);
  c.keep([`${work.mount}/Projects/Interviews.zip`]);
  eq('keep → kept, pushed', [c.status([`${work.mount}/Projects/Interviews.zip`])[`${work.mount}/Projects/Interviews.zip`].st, !!pushed], ['kept', true]);
  eq('free skips kept', c.free([`${work.mount}/Projects/Interviews.zip`]).skipped.map((x) => x.reason), ['kept']);
  eq('link; WebDAV has none', [!!c.link(`${work.mount}/Projects/Floor plan.pdf`, '7d').url, c.link(`${H}/Cloud/Home NAS/Shared`, '7d').error], [true, 'unsupported']);
  eq('links shape', c.links(work.id).every((l) => l.path && l.url && 'expires' in l && 'made' in l), true);
  eq('remove with pending', c.remove(work.id, { discardPending: false }).error, 'pending');
  const si = c.beginSignIn('dropbox', 'Mine', {});
  eq('sign-in shape', [!!si.id, !!si.url, si.expiresAt > 0, pushed.signin.phase], [true, true, true, 'waiting']);
  for (const f of timers.splice(0)) f();
  eq('sign-in finishes', [pushed.signin.phase, pushed.accounts.some((a) => a.name === 'Mine')], ['done', true]);
  const q1 = c.add('iclouddrive', 'Phone', {});
  eq('a question from add (17.2)', [!!q1.question, q1.question.state], [true, 'mock-2fa']);
  const q2 = await c.answer('mock-2fa', '12');
  eq('a wrong answer asks again', !!q2.question, true);
  const doneP = c.answer('mock-2fa', '123456');
  for (const f of timers.splice(0)) f();
  const done = await doneP;
  eq('the right answer makes the account', [!!done.id, pushed.accounts.some((a) => a.name === 'Phone')], [true, true]);
  const ms = c.measure(done.id); for (const f of timers.splice(0)) f();
  eq('measure answers bytes and count, about.measuredAt set', [(await ms).count > 0, !!pushed.accounts.find((a) => a.id === done.id).about.measuredAt], [true, true]);
}

// ---- every text the model and the screens name is in each catalog ----
{
  const dynamic = [...M.STATUSES.map((s) => `cloud.status.${s}`), ...M.EXPIRY.map((x) => `cloud.expiry.${x}`), ...M.GROUPS.map((g) => `cloud.group.${g}`),
    ...['empty', 'long', 'chars', 'taken'].map((x) => `cloud.name.${x}`), ...['files', 'other', 'trash'].map((x) => `cloud.space.part.${x}`),
    ...SKIP_NOTES.map((x) => `cloud.check.note.${x}`), ...CHECK_STEPS.map((x) => `cloud.check.step.${x}`)];
  const src = fs.readFileSync(path.join(root, 'sdk/cloudmodel.js'), 'utf8');
  const named = [...src.matchAll(/'(cloud\.[a-z]+\.[A-Za-z]+)'/g)].map((m) => m[1]);
  for (const lang of ['en', 'es', 'fr', 'it', 'pt']) {
    const cat = JSON.parse(fs.readFileSync(path.join(root, `assets/locales/${lang}/cloud.json`), 'utf8'));
    const missing = [...new Set([...dynamic, ...named])].filter((k) => !(k.slice(6) in cat));
    eq(`${lang}: every key`, missing, []);
  }
}


// ---- verified providers (docs/CLOUD.md 19) ----
{
  const data = JSON.parse(fs.readFileSync(path.join(root, 'assets/cloud/providers.json'), 'utf8'));
  const v = Object.entries(data.verified || {});
  eq('verified: only tested kinds, each with since, date and evidence', v.every(([k, e]) => /^[a-z0-9]+$/.test(k) && /^\d+\.\d+\.\d+(\.\d+)?$/.test(e.since) && /^\d{4}-\d{2}-\d{2}$/.test(e.date)
    && /^(maintainer test: .{20,}|issue #\d+)/.test(e.evidence)), true);
  eq('verified today (#80, #81, #216, #693: issue reports; onedrive, iclouddrive: the maintainer\'s own accounts)', v.map(([k]) => k).sort(), ['drive', 'filen', 'iclouddrive', 'mega', 'onedrive', 'protondrive', 's3', 'sftp', 'webdav']);
  eq('Google Photos stays not verified (#217: it works only in part)', 'gphotos' in (data.verified || {}), false);
  eq('#80 #81 evidence names the issue', [data.verified.mega.evidence.startsWith('issue #80'), data.verified.filen.evidence.startsWith('issue #81')], [true, true]);
  eq('#693: Google Drive, verified and named', [data.verified.drive.evidence.startsWith('issue #693'), M.isVerified('drive', data)], [true, true]);
  eq('#195: filen confirmed again on 0.8.9', data.verified.filen.evidence.includes('issue #195'), true);
  // #195: the package carries the file lord-server reads (0.8.9's left it out: every provider read "not verified")
  const mkdeb = fs.readFileSync(path.join(root, 'tools/iso/mkdeb.sh'), 'utf8');
  eq('#195: mkdeb.sh installs assets/cloud', /^cp -r [^\n]*\bassets\/cloud\b[^\n]*"\$L\/assets\/"/m.test(mkdeb), true);
  // #195: an item without its own verified (lord-server found no providers.json) falls back on the bundled file
  const filen = { kind: 'filen', label: 'Filen', group: 'server', hint: '', fields: [] };
  eq('#195: no verified from lord-server: the bundled file decides', M.splitProviders([filen], data).verified.length, 1);
  eq('#195: lord-server\'s false still wins', M.splitProviders([{ ...filen, verified: false }], data).verified.length, 0);
  const P = (kind, label, group) => ({ kind, label, group, hint: '', fields: [] });
  const list = [P('box', 'Box', 'oauth'), P('dropbox', 'Dropbox', 'oauth'), P('webdav', 'WebDAV', 'server'), P('sftp', 'SFTP', 'server'), P('smb', 'SMB', 'server'),
    P('s3', 'S3', 'object'), P('b2', 'Backblaze B2', 'object'), P('crypt', 'Encrypted folder', 'crypt')];
  const sp = M.splitProviders(list, data);
  eq('verified first, by kind', sp.verified.map((g) => [g.group, g.items.map((p) => p.kind)]), [['server', ['webdav', 'sftp']], ['object', ['s3']]]);
  eq('the rest not verified, all of them, closed', [sp.unverified.flatMap((g) => g.items.map((p) => p.kind)), sp.unverifiedCount, sp.open], [['box', 'dropbox', 'smb', 'b2', 'crypt'], 5, false]);
  eq('search opens Not verified yet when it matches', [M.splitProviders(list, data, 'drop').open, M.splitProviders(list, data, 'dav').open, M.splitProviders(list, data, '', [], true).open], [true, false, true]);
  eq('search looks in both', M.splitProviders(list, data, 's').verified.length > 0 && M.splitProviders(list, data, 's').unverifiedCount > 0, true);
  eq('own app offered: OAuth not verified only', [M.ownAppOffered(list[0], data), M.ownAppOffered(list[2], data), M.ownAppOffered(list[0], { verified: { box: {} } }), M.ownAppOffered(null, data)], [true, false, false, false]);
  eq('rclone pages', ['drive', 'gcs', 'nextcloud', 'b2', 'x y'].map(M.rcloneDocsUrl), ['https://rclone.org/drive/', 'https://rclone.org/googlecloudstorage/', 'https://rclone.org/webdav/', 'https://rclone.org/b2/', 'https://rclone.org/overview/']);
  eq('redirect', M.OAUTH_REDIRECT, 'http://127.0.0.1:53682/');
}

// ---- Check This Account: the report and GitHub ----
{
  const steps = CHECK_STEPS.map((id, i) => ({ id, result: i === 7 ? 'skipped' : 'pass', ms: 10 * i + 0.4, note: i === 7 ? 'noLinks' : '' }));
  const personal = { name: 'Ana Secret Work', mount: '/home/ana/Cloud/Ana Secret Work', email: 'ana@example.test', message: 'token abc123 for ana@example.test',
    url: 'https://share.example.test/s/XZk4p9', path: '/home/ana/Cloud/Ana Secret Work/taxes.pdf' };
  const rep = buildReport({ ...personal, version: '0.8.8.5', arch: 'x86_64', rclone: 'v1.75.2', kind: 'pcloud', label: 'pCloud', verified: false, ownApp: true,
    aboutFields: aboutFields({ total: 1, used: 2, email: 'ana@example.test' }), linksSupported: true,
    steps: [...steps, { id: 'secret', result: 'pass', ms: 1, note: 'x' }, { id: 'free', result: 'fail', note: '/home/ana/Cloud/taxes.pdf' }] });
  eq('report: nothing personal', ['Ana', 'Secret', 'ana@', 'example.test', 'abc123', 'XZk4', 'taxes', '/home'].filter((w) => rep.includes(w)), []);
  eq('report: what it says', ['LordOS: 0.8.8.5 (x86_64)', 'rclone: v1.75.2', 'Provider: pCloud (pcloud)', 'Verified on LordOS: no', 'Own app: yes', 'Space info: total, used', 'Links supported: yes',
    '  link      skipped  70 ms      noLinks', 'Result: 9 passed, 1 failed, 1 skipped'].filter((l) => !rep.includes(l)), []);
  eq('report: only the check\'s steps', rep.includes('secret'), false);
  // #81: a step skipped for a feature the provider lacks says it isn't a failure; a failed step never gets that phrase
  eq('#81 report: a skip explained', [rep.includes('  link      skipped  70 ms      noLinks (the provider has no links, not a failure)'),
    buildReport({ steps: [{ id: 'link', result: 'fail', note: 'noLinks' }, { id: 'read', result: 'skipped', note: 'notReached' }] }).split('\n').filter((l) => l.startsWith('  ') && l.includes('(')).map((l) => l.trim())],
  [true, ['read      skipped  0 ms       notReached (not run: an earlier step failed)']]);
  eq('report: an odd version or label stays plain', buildReport({ version: 'x\nEvil: 1', label: 'A\nB', steps: [] }).split('\n').length, 10);
  eq('works', [checkWorks(steps), checkWorks([{ result: 'fail' }]), checkWorks([{ result: 'fail' }, { result: 'fail' }, { result: 'fail' }])], ['yes', 'partly', 'no']);
  const u = issueUrl({ label: 'pCloud', report: rep, version: '0.8.8.5 · Beta' });
  eq('issue url', [u.startsWith('https://github.com/lordbasex/LordOS/issues/new?template=cloud-provider.yml&title=Cloud%20provider%3A%20pCloud&provider=pCloud&version=0.8.8.5%20%C2%B7%20Beta&report='),
    decodeURIComponent(u.split('&report=')[1]) === rep], [true, true]);
  eq('issue url without a report (Add Account\'s line)', issueUrl({ label: 'Box' }), 'https://github.com/lordbasex/LordOS/issues/new?template=cloud-provider.yml&title=Cloud%20provider%3A%20Box&provider=Box');
  eq('special characters encoded', issueUrl({ label: 'A&B=C #1' }).includes('provider=A%26B%3DC%20%231'), true);
  const long = Array.from({ length: 900 }, (_, i) => `  line ${i} ä€`).join('\n');
  const lu = issueUrl({ label: 'X', report: long });
  eq('long report: under the limit, truncated at a line, said so', [lu.length <= ISSUE_URL_MAX, decodeURIComponent(lu.split('&report=')[1]).endsWith('\n[truncated]'), /line \d+ ä€\n\[truncated\]$/.test(decodeURIComponent(lu.split('&report=')[1]))], [true, true, true]);
  const one = issueUrl({ label: 'X', report: 'y'.repeat(20000) });
  eq('one huge line: under the limit', [one.length <= ISSUE_URL_MAX, one.endsWith(encodeURIComponent('\n[truncated]'))], [true, true]);
  // #79: lord.apps.launchUri takes a web address of at most 3000 characters, and none of ! ' ( ) * (apps.c)
  const real = buildReport({ version: '0.8.8.6 · Beta', arch: 'x86_64', rclone: 'v1.75.2', kind: 'onedrive', label: 'Microsoft OneDrive (Business)', verified: false, ownApp: false,
    aboutFields: ['total', 'used', 'free', 'trashed'], linksSupported: true, steps: CHECK_STEPS.map((id) => ({ id, result: 'pass', ms: 123456 })) });
  const ru = issueUrl({ label: 'Microsoft OneDrive (Business)', report: real, version: '0.8.8.6 · Beta' });
  eq('#79: a real report fits the launcher whole, in its characters', [ISSUE_URL_MAX <= 3000, ru.length <= ISSUE_URL_MAX, /^[A-Za-z0-9:/.\-_@[\]?=&%#+~,;]+$/.test(ru), decodeURIComponent(ru.split('&report=')[1]) === real],
    [true, true, true, true]);
  eq('#79: ! \' ( ) * encoded', [encodeQuery("a(b)!'*"), issueUrl({ label: 'X (y)' }).includes('provider=X%20%28y%29')], ['a%28b%29%21%27%2A', true]);
  eq('the template exists with those field ids', ['id: provider', 'id: works', 'id: report', 'id: version', 'cloud-provider'].every((x) => fs.readFileSync(path.join(root, '.github/ISSUE_TEMPLATE/cloud-provider.yml'), 'utf8').includes(x)), true);
}

// ---- Check This Account: the run, against stand-ins ----
{
  eq('random bytes: repeatable, not flat', [hashBytes(randomBytes(64, 7)) === hashBytes(randomBytes(64, 7)), hashBytes(randomBytes(64, 7)) === hashBytes(randomBytes(64, 8)), new Set(randomBytes(256, 3)).size > 100], [true, false, true]);
  eq('hash sees one byte', hashBytes(new Uint8Array([1, 2, 3])) === hashBytes(new Uint8Array([1, 2, 4])), false);
  eq('check folder', [checkFolder({ group: 'server', mount: '/m' }, [], 't').path, checkFolder({ group: 'object', mount: '/m' }, [{ name: 'zeta', dir: true }, { name: 'alpha', dir: true }, { name: 'f', dir: false }], 't').path,
    checkFolder({ group: 'object', mount: '/m' }, [], 't').path], ['/m/.lordos-check-t', '/m/alpha/.lordos-check-t', '/m/lordos-check-t']);
  // a world: files in a map, a cloud that sends what is written up after two looks, a clock that sleeps instantly
  const world = (opts = {}) => {
    let clock = 1.7e12, frees = 0;
    const files = new Map([['/h/Cloud/W', 'dir'], ['/h/Cloud/W/docs', 'dir']]);
    const st = new Map();
    const looks = new Map();
    const trash = [];
    let jobs = [], notEmpty = opts.notEmpty || 0;
    const moves = [];
    for (const [k, v] of opts.files || []) files.set(k, v);
    const acc = { id: 'a1', name: 'W', mount: '/h/Cloud/W', group: opts.group || 'server', linksSupported: !!opts.links, about: null, up: { files: 0 }, kind: 'webdav' };
    const fsx = {
      home: () => '/h', list: (p) => [...files.keys()].filter((k) => k.startsWith(`${p}/`) && !k.slice(p.length + 1).includes('/')).map((k) => ({ name: k.split('/').pop(), dir: files.get(k) === 'dir' })),
      mkdir: (p) => files.set(p, 'dir'), write: (p, d) => { files.set(p, new Uint8Array(d)); st.set(p, 'up'); acc.up = { files: 1 }; },
      read: (p) => { const d = files.get(p); return (opts.corrupt ? d.map((x, i) => (i ? x : x ^ 1)) : d).buffer; },
      stat: (p) => { const d = files.get(p); if (!d) throw Object.assign(new Error(`ENOENT ${p}`), { code: 'fs.notFound' }); return d === 'dir' ? { dir: true, size: 0 } : { dir: false, size: d.length }; },
      // #243: opts.notEmpty removals of a folder read "not empty" (the provider still lists the file it just deleted):
      // the job copies everything and removes the files, but the folder stays and the job fails as fsops.c says
      move: (a, b) => {
        moves.push(a);
        for (const k of [...files.keys()]) if (k === a || k.startsWith(`${a}/`)) { files.set(b + k.slice(a.length), files.get(k)); files.delete(k); }
        acc.up = { files: 0 };
        if (files.get(b) === 'dir' && notEmpty-- > 0) { files.set(a, 'dir'); jobs.push({ id: 9, done: true, failed: true, error: 'fs.moveRemoveFailed errno=ENOTEMPTY' }); return 9; }
        jobs.push({ id: 9, done: true }); return 9;
      },
      jobs: () => jobs, forgetJob: () => { jobs = []; },
      trash: (p) => {
        if (!files.has(p)) throw Object.assign(new Error(''), { code: 'fs.notFound' });
        trash.push({ id: `t${trash.length + 1}`, original: p }); for (const k of [...files.keys()]) if (k === p || k.startsWith(`${p}/`)) files.delete(k);
      }, trashList: () => trash,
      removeFromTrash: (id) => { trash.splice(trash.findIndex((x) => x.id === id), 1); },
    };
    const cl = {
      state: () => ({ accounts: [acc] }), refreshAbout: () => { if (!opts.noAbout) acc.about = { used: 5, total: 10 }; },
      status: (ps) => Object.fromEntries(ps.map((p) => {
        const n = (looks.get(p) || 0) + 1; looks.set(p, n);
        if (opts.fail && st.get(p) === 'up') return [p, { st: 'error', error: 'cloud.transferFailed' }];
        if (st.get(p) === 'up' && n > 2) { st.set(p, opts.kept ? 'kept' : 'here'); acc.up = { files: 0 }; }
        if (!st.get(p) && acc.up.files) acc.up = { files: 0 };
        return [p, { st: st.get(p) || 'cloud' }];
      })),
      free: (ps) => { if (opts.kept) { frees++; return { freed: 0, skipped: [{ path: ps[0], reason: 'kept' }] }; } st.set(ps[0], 'cloud'); return { freed: CHECK_SIZE, skipped: [] }; },
      link: async () => ({ url: 'https://x.test/s/1' }), unlink: async () => ({ ok: true }),
    };
    return { acc, files, trash, moves, frees: () => frees, clock: () => clock, env: { fs: fsx, cloud: cl, sleep: async (ms) => { clock += ms; }, now: () => clock } };
  };
  const res = (s) => s.map((x) => `${x.id}:${x.result}${x.note ? `(${x.note})` : ''}`).join(' ');
  let w = world({ links: true });
  let seen = 0;
  let out = await runCheck(w.acc, w.env, () => { seen++; });
  eq('a good account: every step passes', res(out), CHECK_STEPS.map((id) => `${id}:pass`).join(' '));
  eq('steps reported as they go', seen >= CHECK_STEPS.length, true);
  eq('nothing left: not in the cloud, not in the home, not in the Trash', [[...w.files.keys()].filter((k) => k.includes('lordos-check')), w.trash.length], [[], 0]);
  w = world({ noAbout: true });
  out = await runCheck(w.acc, w.env);
  eq('no space info, no links: skipped, not failed', [out[0].result, out[0].note, out.find((x) => x.id === 'link').note], ['skipped', 'noSpaceInfo', 'noLinks']);
  w = world({ fail: true });
  out = await runCheck(w.acc, w.env);
  eq('an upload that fails: that step fails, the rest is skipped, the folder still goes', res(out).replace(/about:\w+ /, ''),
    'list:pass folder:pass write:pass up:fail(cloud.transferFailed) free:skipped(notReached) read:skipped(notReached) link:skipped(notReached) delete:pass deleteUp:pass');
  eq('and nothing left', [...w.files.keys()].filter((k) => k.includes('lordos-check')), []);
  w = world({ corrupt: true });
  out = await runCheck(w.acc, w.env);
  eq('different bytes back: read fails', out.find((x) => x.id === 'read').note, 'cloud.checkMismatch');
  // #71: an account kept on this computer: its files are never freed, so the step is skipped (not 40 s, then failed)
  w = world({ kept: true, links: true });
  const t0 = w.clock();
  out = await runCheck(w.acc, w.env);
  eq('#71 kept account: free skipped (kept), the rest passes', res(out), CHECK_STEPS.map((id) => (id === 'free' ? 'free:skipped(kept)' : `${id}:pass`)).join(' '));
  eq('#71 kept account: free not tried for 40 s', [w.frees(), out.find((x) => x.id === 'free').ms < 5000, w.clock() - t0 < 60e3], [0, true, true]);
  eq('#71 kept: the report says it is not a failure', buildReport({ steps: out }).includes('free      skipped  0 ms       kept (the account keeps its files on this computer'), true);
  w = world({ group: 'object' });
  out = await runCheck(w.acc, w.env);
  eq('object storage: inside the first bucket', [out.every((x) => x.result !== 'fail'), [...w.files.keys()].some((k) => k.startsWith('/h/.cache/'))], [true, false]);
  w = world();
  w.env.fs.mkdir = () => { throw Object.assign(new Error('EACCES /home/ana/Cloud/Ana Secret'), { code: 'sys.errno' }); };
  out = await runCheck(w.acc, w.env);
  eq('an error\'s text never becomes a note (it can hold a path)', [out.find((x) => x.id === 'folder').note, out.some((x) => /Ana|home/.test(x.note))], ['sys.errno', false]);
  // 2026-11-23: Settings hands the check calls that answer later (off lord-server's main thread); every one is awaited
  w = world({ links: true });
  const later = (fn) => (...a) => Promise.resolve().then(() => Promise.resolve()).then(() => fn(...a));         // answers a few turns later
  for (const k of ['list', 'mkdir', 'stat', 'write', 'read', 'trash']) w.env.fs[k] = later(w.env.fs[k]);
  out = await runCheck(w.acc, w.env);
  eq('calls that answer later: every step passes, nothing left', [res(out), [...w.files.keys()].filter((k) => k.includes('lordos-check'))],
    [CHECK_STEPS.map((id) => `${id}:pass`).join(' '), []]);
  // #243: pCloud lists the folder as not empty for a moment after its file went; the removal is tried again
  const ours = (w) => [...w.files.keys()].filter((k) => k.includes('lordos-check'));
  for (const times of [1, 2]) {
    w = world({ links: true, notEmpty: times });
    const t1 = w.clock();
    out = await runCheck(w.acc, w.env);
    eq(`#243 not empty ${times}x, then removed: every step passes, nothing left in the cloud, the home or the Trash`, [res(out), ours(w), w.trash.length, w.clock() - t1 < 30e3],
      [CHECK_STEPS.map((id) => `${id}:pass`).join(' '), [], 0, true]);
  }
  w = world({ notEmpty: 99 });
  const t2 = w.clock();
  out = await runCheck(w.acc, w.env);
  const del = out.find((x) => x.id === 'delete');
  eq('#243 a folder that stays not empty: delete fails after about 10 s, the home copies go', [del.result, del.note, del.ms >= 10e3 && del.ms < 12e3, ours(w).filter((k) => k.startsWith('/h/.cache')), w.trash.length, w.clock() - t2 < 15e3],
    ['fail', 'cloud.checkDeleteFailed', true, [], 0, true]);
  // a folder still listing a file is waited on, never copied again
  w = world({ notEmpty: 1 });
  const realMove = w.env.fs.move;
  w.env.fs.move = (a, b) => { const r = realMove(a, b); if (w.moves.length === 1) w.files.set(`${a}/check.bin`, new Uint8Array(4)); return r; };
  out = await runCheck(w.acc, w.env);
  eq('#243 a folder that still lists a file: never moved again', [out.find((x) => x.id === 'delete').result, w.moves.length, ours(w).filter((k) => k.startsWith('/h/Cloud'))],
    ['fail', 1, ['/h/Cloud/W/.lordos-check-' + w.moves[0].split('-').pop(), `${w.moves[0]}/check.bin`]]);
  // #243: what an earlier failed check left goes on the next one; only our exact names holding nothing or check.bin
  const M1 = '/h/Cloud/W/.lordos-check-0123456789', M2 = '/h/Cloud/W/.lordos-check-abcdef0123', M3 = '/h/Cloud/W/.lordos-check-fedcba9876';
  const keep = ['/h/Cloud/W/.lordos-check-x', '/h/Cloud/W/.lordos-check-ABCDEF0123', '/h/Cloud/W/lordos-check-0123456789', `${M3}/notes.txt`, `${M3}`, '/h/Cloud/W/docs/.lordos-check-1111111111'];
  w = world({ links: true, files: [[M1, 'dir'], [`${M1}/check.bin`, new Uint8Array(CHECK_SIZE)], [M2, 'dir'], [M3, 'dir'], [`${M3}/notes.txt`, new Uint8Array(3)],
    ['/h/Cloud/W/.lordos-check-x', 'dir'], ['/h/Cloud/W/.lordos-check-ABCDEF0123', 'dir'], ['/h/Cloud/W/lordos-check-0123456789', 'dir'], ['/h/Cloud/W/docs/.lordos-check-1111111111', 'dir']] });
  out = await runCheck(w.acc, w.env);
  eq('#243 leftovers: ours go, anything else stays, the check passes, the home and the Trash are clean', [res(out), ours(w).sort(), w.trash.length],
    [CHECK_STEPS.map((id) => `${id}:pass`).join(' '), keep.sort(), 0]);
  w = world({ files: [[M1, 'dir'], [`${M1}/check.bin`, new Uint8Array(CHECK_SIZE + 1)], [M2, 'dir'], [`${M2}/check.bin`, 'dir']] });
  out = await runCheck(w.acc, w.env);
  eq('#243 leftovers: a larger check.bin, or a folder named check.bin, stays', [out.every((x) => x.result !== 'fail'), ours(w).sort()], [true, [M1, `${M1}/check.bin`, M2, `${M2}/check.bin`].sort()]);
  w = world({ group: 'object', files: [['/h/Cloud/W/lordos-check-0123456789', 'dir'], ['/h/Cloud/W/docs/.lordos-check-0123456789', 'dir'], ['/h/Cloud/W/docs/.lordos-check-0123456789/check.bin', new Uint8Array(8)]] });
  out = await runCheck(w.acc, w.env);
  eq('#243 leftovers in object storage: the old bucket and the folder in the first bucket go', [out.every((x) => x.result !== 'fail'), ours(w)], [true, []]);
  const cloudSrc = fs.readFileSync(path.join(root, 'apps/settings/Cloud.jsx'), 'utf8');
  const checkFsSrc = cloudSrc.slice(cloudSrc.indexOf('const checkFs = {'), cloudSrc.indexOf('const checkRev'));
  eq('Settings: the check touches the account only off the main thread', [/fs\.listAsync/.test(checkFsSrc), /fs\.statAsync/.test(checkFsSrc), /fs\.mkdirAsync/.test(checkFsSrc),
    /list: \(p\) => lord\.fs\.list|stat: \(p\) => lord\.fs\.stat|read: \(p, m\) => lord\.fs\.read\(p/.test(checkFsSrc)], [true, true, true, false]);
}


// ---- 17.2: providers from rclone, questions, notes, Measure, delete in the cloud ----
{
  const P = (kind, label, group, description, verified) => ({ kind, label, group, description, verified, fields: [] });
  const list = [P('drive', 'Drive Thing', 'oauth', 'Files of a large drive', false), P('webdav', 'WebDAV', 'server', 'Any WebDAV server', true),
    P('koofr', 'Koofr', 'server', 'European storage', false), P('s3', 'S3', 'object', 'Amazon S3 compliant', true)];
  const sp = M.splitProviders(list, { verified: {} });
  eq('the item\'s own verified wins over the file', [sp.verified.flatMap((g) => g.items.map((p) => p.kind)), sp.unverified.flatMap((g) => g.items.map((p) => p.kind))], [['webdav', 's3'], ['drive', 'koofr']]);
  eq('search by description', M.splitProviders(list, {}, 'european').unverified.flatMap((g) => g.items.map((p) => p.kind)), ['koofr']);
  eq('labels untouched (rclone\'s names)', M.groupProviders(list).flatMap((g) => g.items.map((p) => p.label)), ['Drive Thing', 'WebDAV', 'Koofr', 'S3']);
  eq('own app from the item', [M.ownAppOffered(list[0], {}), M.ownAppOffered({ ...list[0], verified: true }, {})], [true, false]);
  const q = (o) => ({ state: 's', name: 'n', help: 'h', type: 'string', examples: [], isPassword: false, required: true, default: '', ...o });
  eq('question inputs', [M.questionInput(q({})).input, M.questionInput(q({ isPassword: true })).input, M.questionInput(q({ type: 'bool', default: true })), M.questionInput(q({ type: 'int' })).input,
    M.questionInput(q({ examples: [{ value: 'a', help: 'Choice A' }, { value: 'b', help: 'Choice B' }], default: 'b' }))],
    ['text', 'password', { input: 'bool', options: [], value: 'true' }, 'number', { input: 'choice', options: [['a', 'Choice A'], ['b', 'Choice B']], value: 'b' }]);
  eq('answers', [M.questionAnswer(q({}), ' 123456 '), M.questionAnswer(q({}), ''), M.questionAnswer(q({ required: false }), ''), M.questionAnswer(q({ type: 'bool' }), 'true'),
    M.questionAnswer(q({ type: 'int' }), 'x'), M.questionAnswer(q({ type: 'int' }), '42'), M.questionAnswer(q({ isPassword: true }), ' p w ')], ['123456', null, '', 'true', null, '42', ' p w ']);
  eq('notes before a provider', [M.notesFor('iclouddrive').length, M.notesFor('webdav')], [4, []]);
  eq('#65: a refused password says which one', [M.errorHint('iclouddrive', { error: 'cloud.authFailed' }), M.errorHint('iclouddrive', { error: { code: 'cloud.badPassword' } }),
    M.errorHint('iclouddrive', { error: 'cloud.unreachable' }), M.errorHint('webdav', { error: 'cloud.authFailed' }), M.errorHint('iclouddrive', null)],
  ['cloud.notes.iclouddrive.password', 'cloud.notes.iclouddrive.password', null, null, null]);
  const cat = JSON.parse(fs.readFileSync(path.join(root, 'assets/locales/en/cloud.json'), 'utf8'));
  eq('the notes are in the catalog', M.notesFor('iclouddrive').every((k) => k.slice(6) in cat), true);
  eq('measure: only an answer without a total', [M.canMeasure({ used: 5 }), M.canMeasure({ used: 5, total: 9 }), M.canMeasure(null)], [true, false, false]);
  eq('measured line', [M.measuredLine({ used: 7 }, String, () => 'x'), M.measuredLine({ used: 7e9, measuredAt: 1.7e12 }, (n) => `${n / 1e9} GB`, () => 'today')],
    [null, { key: 'cloud.measure.done', vars: { used: '7 GB', when: 'today' } }]);
  const accs = [acc('1', 'Work', { provider: 'pCloud', trashSupported: true }), acc('2', 'NAS', { provider: 'WebDAV' })];
  const t = M.splitTrash([`${H}/Documents/a`, `${H}/Cloud/Work/x`, `${H}/Cloud/Work/y`, `${H}/Cloud/NAS/z`, `${H}/Cloud/Work`], accs);
  eq('Move to Trash: local, then each account; an account\'s own folder never', [t.local, t.cloud.map((g) => [g.acc.id, g.paths.length])], [[`${H}/Documents/a`], [['1', 2], ['2', 1]]]);
  eq('the question: its trash, or no undo', [M.deletePrompt(accs[0], 2), M.deletePrompt(accs[1], 1).detail.key],
    [{ title: { key: 'cloud.delete.title', vars: { provider: 'pCloud', count: 2 } }, detail: { key: 'cloud.delete.toTrash', vars: { provider: 'pCloud' } } }, 'cloud.delete.final']);
  const src = fs.readFileSync(path.join(root, 'apps/files/index.jsx'), 'utf8');
  eq('Files: Move to Trash and dragging to the Trash go through the cloud split', [/splitTrash\(paths, cf\.accounts\)/.test(src), /target === 'trash:'\) \{ trashRef\.current/.test(src)], [true, true]);
}

// ---- Cloud's sheets stay in the Settings window; a sign-in waits inline and opens the page once ----
{
  const src = fs.readFileSync(path.join(root, 'apps/settings/Cloud.jsx'), 'utf8');
  const idx = fs.readFileSync(path.join(root, 'apps/settings/index.jsx'), 'utf8');
  const files = fs.readFileSync(path.join(root, 'apps/files/cloud.jsx'), 'utf8');
  eq('no Cloud sheet in the shell\'s modal layer (Settings, Files)', [/<Layer\b/.test(src), /<Layer\b/.test(files)], [false, false]);
  eq('the sheets are drawn at the Settings window\'s root', /section === 'cloud' \? <CloudSheets handsDeny=\{denied\} \/> : null/.test(idx), true);
  eq('the sign-in waits inline in the pane, not in a sheet', [/v\.signin \? <SignInCard/.test(src), /kind: 'signin'/.test(src)], [true, false]);
  eq('every sign-in goes through one guarded start', [(src.match(/cloud\.beginSignIn\(/g) || []).length, /if \(signinStarting\) return;/.test(src)], [1, true]);
  eq('the page isn\'t opened again on start (only by its button)', (src.match(/cloud\.openSignInPage\(/g) || []).length, 1);
}


// ---- the credentials form, an account that isn't connected (the Pi test) ----
{
  const F = (name, o = {}) => ({ name, label: '', help: '', secret: false, required: false, default: '', examples: [], ...o });
  eq('short labels from rclone\'s help', [M.shortLabel('Raw PEM-encoded private key.\n\nIf specified, will override key_file.', 'key_pem'),
    M.shortLabel('When set forces the usage of the ssh-agent.', 'key_use_agent'), M.shortLabel('SSH host to connect to.\n\nE.g. "example.com".', 'host'),
    M.shortLabel('', 'odd'), M.shortLabel('Path to PEM-encoded private key file (leave blank or set key-use-agent to use ssh-agent).', 'key_file')],
    ['Raw PEM-encoded private key', 'When set forces the usage of the ssh-agent', 'SSH host to connect to', 'odd', 'Path to PEM-encoded private key file']);
  eq('a password is masked, Sensitive host, port, user and domain stay plain', [M.fieldInput(F('host', { secret: true, isPassword: false })).input, M.fieldInput(F('user', { secret: true, isPassword: false })).input,
    M.fieldInput(F('pass', { secret: true, isPassword: true })).input, M.fieldInput(F('pass', { secret: true })).input, M.fieldInput(F('host', { secret: true })).input,
    M.fieldInput(F('port', { secret: true, isPassword: false })).input, M.fieldInput(F('domain', { secret: true, isPassword: false })).input, M.fieldInput(F('apple_id', { secret: true, isPassword: false })).input], ['text', 'text', 'password', 'password', 'text', 'text', 'text', 'text']);
  // (security scan 0.8.9.6.3, F3) every other Sensitive option is a credential: masked, so Hands' reader and screenshots
  // never show it to an agent in a lent Settings → Cloud window
  const sens = ['secret_access_key', 'access_key_id', 'key', 'account', 'bearer_token', 'sas_url', 'client_secret', 'token'];
  eq('every Sensitive credential is masked', sens.map((n) => M.fieldInput(F(n, { secret: true, isPassword: false })).input), sens.map(() => 'password'));
  eq('a masked one even with rclone\'s examples (no menu that shows it)', M.fieldInput(F('key', { secret: true, isPassword: false, examples: ['a', 'b'] })).input, 'password');
  eq('a field that is no secret stays as it was', [M.fieldInput(F('endpoint')).input, M.fieldInput(F('region', { examples: ['us', 'eu'] })).input], ['text', 'choice']);
  eq('switches, menus, numbers', [M.fieldInput(F('a', { type: 'bool' })).input, M.fieldInput(F('a', { default: 'false' })).input, M.fieldInput(F('a', { examples: ['x', 'y', 'z'] })),
    M.fieldInput(F('a', { type: 'int' })).input], ['bool', 'bool', { input: 'choice', options: ['x', 'y', 'z'] }, 'number']);
  const sftp = { kind: 'sftp', fields: ['host', 'user', 'port', 'pass', 'key_pem', 'key_file', 'key_file_pass', 'pubkey', 'key_use_agent', 'use_insecure_cipher', 'disable_hashcheck', 'ssh'].map((n) => F(n, { required: n === 'host' })) };
  const L = M.formLayout(sftp);
  eq('SFTP: Server, Port, User, then the sign-in choice; the rest is advanced', [L.main.map((f) => f.name), L.auth, L.advanced.map((f) => f.name)],
    [['host', 'port', 'user'], { password: 'pass', key: 'key_pem', passphrase: 'key_file_pass' }, ['key_file', 'pubkey', 'key_use_agent', 'use_insecure_cipher', 'disable_hashcheck', 'ssh']]);
  const s3 = { kind: 's3', fields: ['provider', 'env_auth', 'access_key_id', 'secret_access_key', 'region', 'endpoint', 'acl'].map((n) => F(n)) };
  eq('S3: provider, endpoint, region, the keys', M.formLayout(s3).main.map((f) => f.name), ['provider', 'endpoint', 'region', 'access_key_id', 'secret_access_key']);
  eq('WebDAV', M.formLayout({ kind: 'webdav', fields: ['url', 'vendor', 'user', 'pass', 'bearer_token'].map((n) => F(n)) }).main.map((f) => f.name), ['url', 'vendor', 'user', 'pass']);
  const other = { kind: 'koofr', fields: [F('mountid', { default: 'x' }), F('user', { required: true }), F('password', { required: true, secret: true }), F('setmtime', { default: 'true' }), F('endpoint')] };
  eq('another kind: required ones and those without a default (no switches)', [M.formLayout(other).main.map((f) => f.name), M.formLayout(other).advanced.map((f) => f.name)], [['user', 'password', 'endpoint'], ['mountid', 'setmtime']]);
  eq('a key for rclone: one line', M.pemForRclone('-----BEGIN OPENSSH PRIVATE KEY-----\r\nabc\ndef\n-----END OPENSSH PRIVATE KEY-----\n'), '-----BEGIN OPENSSH PRIVATE KEY-----\\nabc\\ndef\\n-----END OPENSSH PRIVATE KEY-----');
  const running = { service: { running: true } }, stopped = { service: { running: false } };
  const locked = { error: 'cloud.keyringLocked', state: 'locked', about: null };
  eq('"the service isn\'t running" only when it isn\'t', [M.explainError('cloud.notRunning', running, locked), M.explainError('cloud.notRunning', running, {}), M.explainError('cloud.notRunning', stopped, locked),
    M.explainError('cloud.measureFailed', running, locked), M.explainError(null, running, locked)], ['cloud.keyringLocked', 'cloud.notConnected', 'cloud.notRunning', 'cloud.measureFailed', null]);
  eq('space: a quota, no quota (Measure), not connected (its reason), not known yet', [M.spaceState({ about: { total: 9, used: 1 } }), M.spaceState({ about: { used: 1 } }), M.spaceState(locked), M.spaceState({ about: null })],
    ['quota', 'noQuota', 'reason', 'unknown']);
  eq('no Measure without an answer', [M.canMeasure(locked.about), M.canMeasure({ used: 1 })], [false, true]);
  eq('unlock', [M.needsUnlock(locked), M.needsUnlock({ state: 'ok' }), M.needsUnlock({ state: 'locked' })], [true, false, true]);
  const src = fs.readFileSync(path.join(root, 'apps/settings/Cloud.jsx'), 'utf8');
  eq('Unlock Keyring… uses the system prompt; the menu bar panel too', [/askKeyringUnlock\(\)/.test(src), /askKeyringUnlock\(\)/.test(fs.readFileSync(path.join(root, 'sdk/cloudstatus.jsx'), 'utf8'))], [true, true]);
  eq('after unlocking: cloud.retry, no restart', [/askKeyringUnlock\(\)\.then\(\(ok\) => \{ if \(ok\) cloud\.retry\(null\)/.test(src), /cloud\.restart\(\);\n/.test(src.split('function unlockKeyring')[1].split('}')[0])], [true, false]);
  eq('Sign In Again names the account by its id (17.2 item 10)', [/accountId: a\.id \}, p \|\|/.test(src), /again: true, accountId: a\.id/.test(src), /sheet\.accountId \? \{ accountId: sheet\.accountId \}/.test(src)], [true, true, true]);
  eq('the form\'s body scrolls between its fixed title and buttons', /<ScrollView style=\{\{ maxHeight: Math\.max\(180, frameH - 220\) \}\}>/.test(src), true);
}

// ---- an account's Details box (GitHub #115): provider, backend, sign-in, server; never a secret ----
{
  const list = [{ kind: 'drive', label: 'Google Drive', group: 'oauth' }, { kind: 'sftp', label: 'SFTP', group: 'server' }];
  eq('details of an OAuth account', M.accountDetails({ id: 'g', kind: 'drive', provider: 'Google Drive', group: 'oauth', host: null, port: null }, list),
    [{ label: 'cloud.details.provider', value: 'Google Drive' }, { label: 'cloud.details.backend', value: 'drive' }, { label: 'cloud.details.signIn', key: 'cloud.group.oauth' }]);
  eq('details of a server account: host and port', M.accountDetails({ kind: 'sftp', provider: 'SSH/SFTP', host: 'nas.lan', port: 2222 }, list).map((r) => r.value || r.key),
    ['SFTP', 'sftp', 'cloud.group.server', 'nas.lan:2222']);
  eq('the account\'s own app is said', M.accountDetails({ kind: 'drive', ownClient: true }, list).pop(), { label: 'cloud.details.app', key: 'cloud.details.ownApp' });
  eq('an unknown group adds no sign-in row', M.accountDetails({ kind: 'x', provider: 'X', group: 'crypt' }, []).map((r) => r.label), ['cloud.details.provider', 'cloud.details.backend']);
  const secrets = { kind: 'webdav', provider: 'WebDAV', group: 'server', pass: 'hunter2', token: '{"access_token":"t"}', secret_access_key: 'k', user: 'alice' };
  eq('nothing but the listed fields reaches the box', JSON.stringify(M.accountDetails(secrets, [])).match(/hunter2|access_token|"k"|alice/), null);
  eq('no account', M.accountDetails(null, list), []);
}

// ---- e2e findings: short provider names, trust questions, errors with details and their field, Measure for S3 ----
{
  eq('provider names: the list\'s label, else the description cut short', [M.providerName({ kind: 's3', provider: 'Amazon S3 Compliant Storage Providers including AWS, Alibaba' }, [{ kind: 's3', label: 'S3' }]),
    M.providerName({ kind: 's3', provider: 'Amazon S3 Compliant Storage Providers including AWS, Alibaba, ArvanCloud' }, []), M.providerName({ kind: 'webdav', provider: 'WebDAV' }), M.providerName({ kind: 'x' })],
    ['S3', 'Amazon S3 Compliant Storage Providers', 'WebDAV', 'x']);
  eq('the delete question uses the short name', M.deletePrompt({ provider: 'Amazon S3 Compliant Storage Providers including AWS' }, 1).title.vars.provider, 'Amazon S3 Compliant Storage Providers');
  eq('trust questions', [M.trustKind({ kind: 'hostKey' }), M.trustKind({ kind: 'certificate' }), M.trustKind({ name: 'config_2fa' }), M.trustKind(null)], ['hostKey', 'certificate', null, null]);
  const d = (x) => x.toISOString().slice(0, 10);
  eq('error details', [M.errorVars({ error: 'cloud.hostKeyChanged', old: 'SHA256:a', new: 'SHA256:b' }, d), M.errorVars({ error: 'cloud.cantRevoke', expires: 1794614400000 }, d).vars.date, M.errorVars({ error: { code: 'cloud.unreachable', host: 'h' } }, d)],
    [{ code: 'cloud.hostKeyChanged', vars: { old: 'SHA256:a', new: 'SHA256:b' } }, d(new Date(1794614400000)), { code: 'cloud.unreachable', vars: { host: 'h' } }]);
  const sftp = { fields: [{ name: 'host' }, { name: 'user' }, { name: 'pass' }] };
  eq('the field an error belongs to', [M.errorField({ error: 'cloud.unreachable' }, sftp), M.errorField({ error: 'cloud.authFailed' }, sftp), M.errorField({ error: 'x', field: 'user' }, sftp), M.errorField({ error: 'cloud.badAddress' }, { fields: [{ name: 'endpoint' }] })],
    ['host', 'pass', 'user', 'endpoint']);
  eq('S3 connected without an answer: Measure', [M.spaceState({ about: null, mounted: true }), M.measurable({ about: null, mounted: true }), M.measurable({ about: { total: 5 }, mounted: true }), M.measurable({ about: null, error: 'cloud.keyringLocked' })],
    ['noQuota', true, false, false]);
  const cat = JSON.parse(fs.readFileSync(path.join(root, 'assets/locales/en/errors.json'), 'utf8'));
  eq('each new error has its own text', ['cloud.hostKeyChanged', 'cloud.certUntrusted', 'cloud.unreachable', 'cloud.badAddress', 'cloud.cantRevoke', 'cloud.notConnected', 'cloud.keyringLocked', 'cloud.noKeyring', 'cloud.notRunning', 'cloud.notFound', 'cloud.badKind'].filter((k) => !cat[k]), []);
  eq('fingerprints shown apart, never as {old}/{new} in the text (U10); the date in its text', [/\{(old|new)\}/.test(cat['cloud.hostKeyChanged'] + cat['cloud.certChanged']), /\{date\}/.test(cat['cloud.cantRevoke'])], [false, true]);
  eq('the fingerprints of a change: the answer\'s, else the account\'s message', [M.changedPrints({ error: 'cloud.hostKeyChanged', old: 'SHA256:a', new: 'SHA256:b' }),
    M.changedPrints(null, { error: 'cloud.hostKeyChanged', message: 'host key is now SHA256:Xy9+/z=' }), M.changedPrints({ error: 'cloud.unreachable' }), M.changedPrints(null, { error: 'cloud.keyringLocked' })],
    [{ old: 'SHA256:a', new: 'SHA256:b' }, { old: null, new: 'SHA256:Xy9+/z=' }, null, null]);
  eq('the owner trusts a changed key (question kind)', M.trustKind({ kind: 'hostKeyChanged', old: 'a', new: 'b' }), 'hostKeyChanged');
  eq('too many attempts has its own text', !!cat['cloud.tooManyAttempts'], true);
  const cl = JSON.parse(fs.readFileSync(path.join(root, 'assets/locales/en/cloud.json'), 'utf8'));
  eq('SFTP\'s note is about the server\'s key (U9)', [/key/i.test(cl['cred.noteSftp']), /certificate/i.test(cl['cred.noteSftp'])], [true, false]);
}

// ---- the e2e first pass: U3, U4, U6, U7 ----
{
  const P = '/c/a.mp4';
  let st = M.mergeStatusHeld({}, { [P]: { st: 'down', pct: 0.9 } }, [P], 1000);
  eq('U3: coming down', [st[P].st, st[P].downAt], ['down', 1000]);
  st = M.mergeStatusHeld(st, { [P]: { st: 'cloud' } }, [P], 3000);
  eq('U3: a stale "in the cloud" right after keeps "coming down"', [st[P].st, st[P].pct], ['down', 1]);
  const here = M.mergeStatusHeld(st, { [P]: { st: 'here' } }, [P], 4000);
  eq('U3: then on this computer', here[P].st, 'here');
  eq('U3: still "in the cloud" long after: it is', M.mergeStatusHeld(st, { [P]: { st: 'cloud' } }, [P], 20000)[P].st, 'cloud');
  eq('U3: Free Up Space goes to the cloud at once', M.mergeStatusHeld({ [P]: { st: 'here' } }, { [P]: { st: 'cloud' } }, [P], 5000)[P].st, 'cloud');
  eq('U4: unmeasured', [M.notMeasured({ used: 0 }), M.notMeasured({ used: 0, measuredAt: 1 }), M.notMeasured({ used: 3 }), M.notMeasured({ total: 5, used: 0 }), M.spaceLine({ used: 0 }, String).key],
    [true, false, false, false, 'cloud.space.notMeasured']);
  const vendor = { name: 'vendor', default: 'fastmail', examples: ['fastmail', 'nextcloud', 'owncloud', 'sharepoint', 'other'] };
  eq('U6: plain WebDAV first and by default', [M.presetField(vendor).examples[0], M.formValues({ fields: [vendor] }).vendor, M.formLayout({ kind: 'webdav', fields: [{ name: 'url' }, vendor] }).main[1].default],
    ['other', 'other', 'other']);
  eq('U6: other fields untouched', M.presetField({ name: 'provider', default: 'AWS', examples: ['AWS', 'Other'] }).default, 'AWS');
  const a = acc('1', 'A', { state: 'syncing', up: { files: 1, name: 'x', bytes: 10, done: 5 } });
  eq('U7: the service stopped: not connected, whatever the account said', [M.stateLine(a, { running: false }).key, M.stateLine(a, { running: true }).key], ['cloud.state.serviceDown', 'cloud.state.uploading']);
  eq('U7: the sidebar dims them with "!"', M.cloudSideItems([a], [], { running: false }).map((x) => [x.dim, x.alert]), [[true, true]]);
  const en = JSON.parse(fs.readFileSync(path.join(root, 'assets/locales/en/cloud.json'), 'utf8'));
  eq('the form promises no fingerprint prompt', /fingerprint/i.test(en['cred.noteServer']), false);
}

// ---- 17.2 items 19–31 in the interface ----
{
  eq('search hits as entries', M.searchEntries([{ path: '/h/Cloud/W/a/Report.pdf', dir: false, size: 5, mtime: 9 }, { path: '/h/Cloud/W/b', dir: true }]),
    [{ name: 'Report.pdf', path: '/h/Cloud/W/a/Report.pdf', dir: false, size: 5, mtime: 9 }, { name: 'b', path: '/h/Cloud/W/b', dir: true, size: 0, mtime: 0 }]);
  eq('S3 links: 1 or 7 days only', [M.expiryChoices({ kind: 's3' }), M.expiryChoices({ kind: 'dropbox' })], [['1d', '7d'], M.EXPIRY]);
  eq('a file only in the cloud can\'t open when the account is offline, locked or not mounted', [M.cantOpen({ state: 'offline' }, { st: 'cloud' }), M.cantOpen({ state: 'locked' }, { st: 'cloud' }),
    M.cantOpen({ state: 'ok', mounted: false }, { st: 'cloud' }), M.cantOpen({ state: 'ok', mounted: true }, { st: 'cloud' }), M.cantOpen({ state: 'offline' }, { st: 'here' })], [true, true, true, false, false]);
  const en = JSON.parse(fs.readFileSync(path.join(root, 'assets/locales/en/cloud.json'), 'utf8'));
  eq('conflicts: ours keeps the name, the cloud copy next to it', [/Your version kept its name/.test(en['notify.conflictBody']), en.cloudCopy, 'thisComputer' in en], [true, 'cloud copy', false]);
  const files = fs.readFileSync(path.join(root, 'apps/files/index.jsx'), 'utf8'), locs = fs.readFileSync(path.join(root, 'apps/files/locations.js'), 'utf8');
  // a cut list is told from the listing's own `truncated` (a folder of exactly 5000 is whole), in every kind of place
  eq('Files: cloud search through cloud.search, a cut list told', [/cloud\.search\(loc\.root, loc\.query\)/.test(files), /out\.capped = !!r\.truncated/.test(files), /out\.capped = !!raw\.truncated/.test(locs), /cappedNotice\(entries, loc\.type/.test(files)], [true, true, true, true]);
  const panels = fs.readFileSync(path.join(root, 'apps/files/panels.jsx'), 'utf8');
  eq('Get Info never spins on a mount (du answers { remote: true })', /du\.remote \|\| du\.failed/.test(panels), true);
}

// ---- N4: the other accounts that kept the old key ----
{
  const accs = [{ id: '1', name: 'Work', old: 'SHA256:a', new: 'SHA256:b', error: 'cloud.hostKeyChanged' }, { id: '2', name: 'Backup', old: 'SHA256:a', error: 'cloud.hostKeyChanged' },
    { id: '3', name: 'Other', old: 'SHA256:z' }, { id: '4', name: 'Plain' }];
  eq('others with the same old key, not the one asking', [M.othersWithKey(accs, { old: 'SHA256:a' }, { id: '1' }), M.othersWithKey(accs, { old: 'SHA256:a' }, { name: 'work' }), M.othersWithKey(accs, { old: 'SHA256:q' }, { id: '1' }), M.othersWithKey(accs, {}, {})], [1, 1, 0, 0]);
  const hp = [{ id: '1', name: 'Work', host: 'nas.test', port: 22 }, { id: '2', name: 'Backup', host: 'NAS.test', port: null }, { id: '3', name: 'Web', host: 'nas.test', port: 2222 },
    { id: '4', name: 'Locked', host: null, old: 'SHA256:a' }, { id: '5', name: 'Drive', host: null }];
  eq('by host:port when known (22 when no port), else by the old key', [M.othersWithKey(hp, { host: 'nas.test', port: 22, old: 'SHA256:a' }, { id: '1' }),
    M.othersWithKey(hp, { host: 'nas.test', port: 2222 }, { name: 'New' }), M.othersWithKey(hp, { host: 'other.test', port: 22, old: 'SHA256:q' }, {})], [2, 1, 0]);
  eq('the account\'s own old and new in its status box', M.changedPrints(null, accs[0]), { old: 'SHA256:a', new: 'SHA256:b' });
  const src = fs.readFileSync(path.join(root, 'apps/settings/Cloud.jsx'), 'utf8');
  eq('the answer passes applyToOthers', /cloud\.answer\(q\.state, 'trust', trust === 'hostKeyChanged' \? \{ applyToOthers: others > 0 && alsoOthers \}/.test(src), true);
}

// ---- right to left: the screens mirror (docs/DESIGN.md "Logical edges") ----
// No one-sided physical edge in Cloud's screens: text aligns to start/end, insets are insetInline*, and a
// physical left/top is only for a cover of the whole box, a place on the screen (the window's frame) or a ring
// drawn over a box of its own size. Chevrons and the back button turn with the direction.
{
  for (const f of ['apps/settings/Cloud.jsx', 'apps/files/cloud.jsx', 'sdk/cloudui.jsx', 'sdk/cloudstatus.jsx']) {
    const lines = fs.readFileSync(path.join(root, f), 'utf8').split('\n');
    const bad = lines.map((l, i) => [l, i + 1]).filter(([l]) => /textAlign: '(left|right)'|\b(margin|padding)(Left|Right)\b|\bborder(Left|Right)/.test(l)
      || (/[{,]\s*(left|right):/.test(l) && !(/\bleft:/.test(l) && /\bright:/.test(l)) && !/left: g\.x/.test(l) && !/left: 0, top: 0 \}/.test(l)));
    eq(`${f}: no one-sided physical edge`, bad.map(([, n]) => n), []);
  }
  const settings = fs.readFileSync(path.join(root, 'apps/settings/Cloud.jsx'), 'utf8');
  eq('chevron and back turn in RTL', [/direction\(\) === 'rtl' \? '‹' : '›'/.test(settings), /direction\(\) === 'rtl' \? '‹' : '›'/.test(fs.readFileSync(path.join(root, 'sdk/settingsmenu.jsx'), 'utf8'))], [true, true]);
}

// ---- browsing (7.3, issue #71): the same statuses don't draw Files again; a cloud folder isn't listed on the volumes tick ----
{
  const a = { '/c/x': { st: 'here' }, '/c/y': { st: 'down', pct: 0.5, downAt: 7 } };
  eq('the same statuses', [M.sameStatus(a, { '/c/x': { st: 'here' }, '/c/y': { st: 'down', pct: 0.5, downAt: 7 } }), M.sameStatus({}, {}), M.sameStatus(a, a)], [true, true, true]);
  eq('a status, a percentage, an error, a hold or a path that changed', [
    M.sameStatus(a, { ...a, '/c/x': { st: 'kept' } }), M.sameStatus(a, { ...a, '/c/y': { ...a['/c/y'], pct: 0.6 } }),
    M.sameStatus(a, { ...a, '/c/x': { st: 'here', error: 'cloud.transferFailed' } }), M.sameStatus(a, { ...a, '/c/y': { ...a['/c/y'], downAt: 8 } }),
    M.sameStatus(a, { '/c/x': a['/c/x'] }), M.sameStatus(a, { '/c/x': a['/c/x'], '/c/z': a['/c/y'] })], [false, false, false, false, false, false]);
  const files = fs.readFileSync(path.join(root, 'apps/files/index.jsx'), 'utf8');
  eq('Files: a cloud folder is listed on its account\'s `listed` and a minute\'s tick, not on the volumes tick',
    /listAcc \? null : volumes, listAcc \? listAcc\.listed : 0, listAcc \? cloudTick : 0/.test(files), true);
  eq('Files: cloud.browse on opening a cloud folder and every minute', /cloud\.browse\(loc\.path\);[\s\S]{0,80}setInterval\(\(\) => \{ cloud\.browse\(loc\.path\)/.test(files), true);
  eq('Files: no statfs in a cloud folder (rclone asks the provider)', /curDir && !curAcc && [^\n]*fs\.free\(curDir\)/.test(files), true);
  const sdkCloud = fs.readFileSync(path.join(root, 'sdk/cloud.js'), 'utf8');
  eq('sdk: cloud.browse goes to lord.cloud.browse', /browse: \(path, force = false\) => \{ if \(has\(\) && typeof lord\.cloud\.browse === 'function'\) lord\.cloud\.browse\(String\(path\), !!force\)/.test(sdkCloud), true);
}

// ---- no longer kept (#598): the mark isn't green, and what the offer to free covers ----
{
  eq('green is only what is kept', [M.STATUS_COLOR.here, M.STATUS_COLOR.kept, M.STATUSES.filter((s) => M.STATUS_COLOR[s] === '#30d158')], ['dim', '#30d158', ['kept']]);
  const acc = (kept, keptSizes) => ({ id: 'c', mount: '/h/Cloud/W', kept, keptSizes });
  const W = '/h/Cloud/W';
  eq('a kept folder, with its size', M.unkept(acc([`${W}/a`, `${W}/b`], [100, 7]), [`${W}/a`]), { paths: [`${W}/a`], bytes: 100 });
  eq('not measured yet: offered without a size', M.unkept(acc([`${W}/a`], [null]), [`${W}/a`]), { paths: [`${W}/a`], bytes: null });
  eq('a file not measured yet: its own size', M.unkept(acc([`${W}/f`], [null]), [`${W}/f`], { [`${W}/f`]: 5 }), { paths: [`${W}/f`], bytes: 5 });
  eq('nothing of it here: nothing to offer', M.unkept(acc([`${W}/a`], [0]), [`${W}/a`]), null);
  eq('kept through a folder above it: it stays kept, nothing to offer', [M.unkept(acc([W], [50]), [`${W}/a`]), M.unkept(acc([W, `${W}/a`], [50, 20]), [`${W}/a`])], [null, null]);
  eq('a folder inside that stays kept isn\'t counted', M.unkept(acc([W, `${W}/a`], [50, 20]), [W]), { paths: [W], bytes: 30 });
  eq('both at once: counted once', M.unkept(acc([W, `${W}/a`], [50, 20]), [`${W}/a`, W]), { paths: [W], bytes: 50 });
  eq('a name that only starts the same', M.unkept(acc([`${W}/a`, `${W}/ab`], [50, 20]), [`${W}/ab`]), { paths: [`${W}/ab`], bytes: 20 });
  eq('not kept, or no account', [M.unkept(acc([], []), [`${W}/a`]), M.unkept(null, ['/x'])], [null, null]);
}

// Sign In Again: a secret left empty keeps the keyring's (an iCloud account asked for its Apple ID and password again)
{
  const ic = { fields: [{ name: 'service', required: true, secret: false }, { name: 'apple_id', required: true, secret: true }, { name: 'password', required: true, secret: true }] };
  eq('add: every required field', M.missingField(ic, { service: 'drive' }), 'apple_id');
  eq('sign in again: the secrets may stay empty', M.missingField(ic, { service: 'drive' }, { again: true }), null);
  eq('sign in again: a field that isn\'t secret is still required', M.missingField(ic, {}, { again: true }), 'service');
}

// the 🔑 in a provider's form: where Passwords may keep its login, and which fields it fills
eq('login sites: a provider\'s own', M.loginSites('iclouddrive'), ['icloud.com', 'apple.com']);
eq('login sites: the server typed is a host, matched exactly', [M.loginSites('webdav'), M.typedHosts({ url: 'https://Cloud.Example.test:8443/remote.php/dav' })], [[], ['cloud.example.test']]);
eq('login sites: nothing to look under', [M.loginSites('s3'), M.typedHosts({})], [[], []]);
eq('login sites: a typed value that isn\'t a host', M.typedHosts({ host: 'a b' }), []);
eq('login fields', [M.loginFields({ fields: [{ name: 'apple_id' }, { name: 'password' }] }), M.loginFields({ fields: [{ name: 'url' }, { name: 'user' }, { name: 'pass' }] }), M.loginFields({ fields: [] })],
  [{ user: 'apple_id', pass: 'password' }, { user: 'user', pass: 'pass' }, { user: null, pass: null }]);

// rclone's known problem with the password-and-code provider: its issue, and the log lines to paste there
eq('known issue: the provider with one', M.knownIssue('iclouddrive'), { key: 'cloud.known.iclouddrive', url: 'https://github.com/rclone/rclone/issues/9966' });
eq('known issue: others have none', [M.knownIssue('onedrive'), M.knownIssue(''), M.knownIssue(null)], [null, null, null]);
{
  const log = ['2026/11/09 17:00:00 NOTICE: onedrive: something else',
    '2026/11/09 17:01:13 NOTICE: iclouddrive: Advanced Data Protection enabled, requesting PCS cookies for iclouddrive',
    '2026/11/09 17:01:14 ERROR : rc: "mount/mount": error: requestPCS(iclouddrive): HTTP error 500 returned body: "Missing X-APPLE-WEBAUTH-TOKEN cookie"',
    '2026/11/09 17:01:15 ERROR : rc: "config/update": error: authSRPInit: HTTP error 400 for someone@example.test at /home/ana/Cloud/iCloud',
    '2026/11/09 17:01:16 ERROR : iclouddrive: GET https://p1.icloud.com/ws?dsid=123&token=abc failed, session ' + 'A'.repeat(40),
    '2026/11/09 17:01:17 ERROR : Mi iCloud de Ana: iclouddrive: couldn\'t list'].join('\n');
  const x = M.rcloneLogExcerpt(log, { kind: 'iclouddrive', header: ['LordOS 0.8.8.7', 'rclone v1.75.2'], own: ['Mi iCloud de Ana', 'ab'], home: '/home/ana' });
  const lines = x.split('\n');
  eq('rclone log: the header, an empty line, then only its lines', [lines[0], lines[1], lines[2], lines.length], ['LordOS 0.8.8.7', 'rclone v1.75.2', '', 8]);
  eq('rclone log: other providers left out', !!(!x.includes('onedrive')), true);
  eq('rclone log: the sign-in step kept', !!(x.includes('authSRPInit')), true);
  eq('rclone log: no e-mail, home, query or token', !!(!/someone@|\/home\/ana|dsid=|token=abc|AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA/.test(x)), true);
  eq('rclone log: replaced, not dropped', !!(x.includes('[e-mail]') && x.includes('~/Cloud/iCloud') && x.includes('https://p1.icloud.com/ws?[…]') && x.includes('[token]')), true);
  eq('rclone log: the account\'s name out, a short word kept', !!(x.includes('[account]: iclouddrive') && !x.includes('Mi iCloud de Ana') && x.includes('Data Protection enabled')), true);
  eq('rclone log: the last lines only', M.rcloneLogExcerpt(log, { kind: 'iclouddrive', max: 2 }).split('\n').length, 3);
  eq('rclone log: nothing about it says so', M.rcloneLogExcerpt('x', { kind: 'webdav' }), '\n(no lines about this provider)');
  eq('rclone log: no kind, nothing', M.rcloneLogExcerpt(log, {}), '');
}

// #206: each "Kept on this computer" row's size is lord-server's measure (keptSizes), never lord.fs.du's 0 on the mount;
// #207: the whole account kept ("In sync") is told apart
{
  const a = acc('k1', 'Work', { kept: [`${H}/Cloud/Work`, `${H}/Cloud/Work/Projects`, `${H}/Cloud/Work/New`], keptSizes: [5000, 1200, null] });
  eq('kept rows with their sizes', M.keptRows(a), [{ path: `${H}/Cloud/Work`, bytes: 5000 }, { path: `${H}/Cloud/Work/Projects`, bytes: 1200 }, { path: `${H}/Cloud/Work/New`, bytes: null }]);
  eq('kept rows: not measured yet (an older lord-server) shows no size, not 0 B', M.keptRows(acc('k2', 'Home', { kept: [`${H}/Cloud/Home/a`] })), [{ path: `${H}/Cloud/Home/a`, bytes: null }]);
  eq('kept rows: a measured 0 is 0', M.keptRows(acc('k3', 'Home', { kept: [`${H}/Cloud/Home/a`], keptSizes: [0] }))[0].bytes, 0);
  eq('kept rows: junk sizes are unknown', M.keptRows(acc('k4', 'Home', { kept: ['x', 'y', 'z'], keptSizes: [-1, 'big', NaN] })).map((r) => r.bytes), [null, null, null]);
  eq('kept rows of nothing', [M.keptRows(null), M.keptRows({})], [[], []]);
  eq('in sync: the whole account kept', [M.keptAll(a), M.keptAll(acc('k5', 'Work', { kept: [`${H}/Cloud/Work/Projects`] })), M.keptAll(null)], [true, false, false]);
  const before = globalThis.lord;
  globalThis.lord = { fs: { home: () => H, mkdir: () => {}, write: () => {}, stat: () => { throw new Error('ENOENT'); } } };
  installCloudMock(H);
  const mc = globalThis.lord.cloud;
  const ws = () => mc.state().accounts.find((x) => x.name === 'Work');
  eq('the dev mock sizes its kept rows', M.keptRows(ws()).every((r) => r.bytes > 0), true);
  mc.keep([`${H}/Cloud/Work/Fresh`]);
  eq('the dev mock: a new kept entry is not measured yet', M.keptRows(ws()).map((r) => r.bytes > 0 ? 'n' : r.bytes), ['n', 'n', 'n', null]);
  mc.unkeep([`${H}/Cloud/Work/Contracts`]);
  eq('the dev mock: sizes follow unkeep', [ws().kept.length, ws().keptSizes.length, M.keptRows(ws())[1].path.endsWith('Templates')], [3, 3, true]);
  globalThis.lord = before;
}

// #184: what each account takes on this computer, and the total that the rows add up to
{
  eq('here of one', M.hereOf({ cacheBytes: 300, keptBytes: 100 }), { size: 300, kept: 100, free: 200 });
  eq('here: all kept, nothing to free', M.hereOf({ cacheBytes: 144, keptBytes: 144 }), { size: 144, kept: 144, free: 0 });
  eq('here: kept never more than the cache', M.hereOf({ cacheBytes: 10, keptBytes: 50 }), { size: 10, kept: 10, free: 0 });
  eq('here: nothing measured', M.hereOf({}), { size: 0, kept: 0, free: 0 });
  eq('here of nothing', M.hereOf(null), { size: 0, kept: 0, free: 0 });
  const accs = [
    { id: 'c2', name: 'Work', cacheBytes: 500, keptBytes: 0 },
    { id: 'c1', name: 'Photos', cacheBytes: 1000, keptBytes: 1000 },
    { id: 'c3', name: 'Empty', cacheBytes: 0, keptBytes: 0 },
    { id: 'c4', name: 'Off', cacheBytes: 70, keptBytes: 0, disabled: true },
  ];
  const h = M.here(accs);
  eq('here: total of the accounts on', [h.size, h.kept, h.free], [1500, 1000, 500]);
  eq('here: rows by name, only those with something here', h.rows.map((r) => [r.id, r.name, r.size, r.kept, r.free]),
    [['c1', 'Photos', 1000, 1000, 0], ['c2', 'Work', 500, 0, 500]]);
  eq('here: the rows add up to the total', h.rows.reduce((s, r) => s + r.size, 0), h.size);
  eq('here: no accounts', M.here([]), { size: 0, kept: 0, free: 0, rows: [] });
}

// a color chosen in Settings → Cloud wins; anything not in the palette is ignored; Automatic is the order rule (#184)
{
  const accs = [{ id: 'a' }, { id: 'b' }];
  M.setChosenColors({ b: M.ACCOUNT_COLORS[5], a: '#123456', c: 'red' });
  eq('chosen color: the palette one wins', M.accountColor(accs, 'b'), M.ACCOUNT_COLORS[5]);
  eq('chosen color: not from the palette, ignored', M.accountColor(accs, 'a'), M.ACCOUNT_COLORS[0]);
  M.setChosenColors(null);
  eq('chosen color: none, the order rule again', M.accountColor(accs, 'b'), M.ACCOUNT_COLORS[1]);
}

// encrypted folders (#265, docs/design/CLOUD-ENCRYPTION.md)
{
  const w = acc('cw', 'Work', { mounted: true });
  const c = acc('cc', 'Private', { kind: 'crypt', parent: 'cw', cryptFolder: 'Encrypted', cryptNames: 'standard', cryptEncoding: 'base64', linksSupported: false, mounted: true });
  const accs = [w, c];
  eq('crypt: isCrypt', [M.isCrypt(c), M.isCrypt(w), M.isCrypt(null)], [true, false, false]);
  eq('crypt: its parent', M.parentOf(c, accs).id, 'cw');
  eq('crypt: a plain account has no parent', M.parentOf(w, accs), null);
  eq('crypt: the encrypted folders in an account', M.cryptChildren(w, accs).map((a) => a.id), ['cc']);
  eq('crypt: offered on a live account, not on an encrypted folder, off or paused', [M.encryptOffered(w), M.encryptOffered(c), M.encryptOffered({ ...w, disabled: true }), M.encryptOffered({ ...w, paused: true })], [true, false, false, false]);
  const tr = (k, v) => (k === 'cloud.crypt.defaultName' ? `${v.name} (Encrypted)` : k);
  eq('crypt: default name', M.cryptDefaultName(w, accs, tr), 'Work (Encrypted)');
  eq('crypt: default name taken gets a number', M.cryptDefaultName(w, [...accs, acc('x', 'work (encrypted)')], tr), 'Work (Encrypted) 2');
  eq('crypt: folder checks', ['Encrypted', 'A/B', '', '/x', 'x/', 'a//b', '../x', 'a/./b', 'a\u0001'].map(M.cryptFolderProblem), [null, null, 'empty', 'bad', 'bad', 'bad', 'bad', 'bad', 'bad']);
  eq('crypt: passphrase checks', [M.passProblem('short'), M.passProblem('twelve chars', 'twelve chars'), M.passProblem('twelve chars', 'twelve charz'), M.passProblem('ññññññññññññ')], ['short', null, 'mismatch', null]);
  eq('crypt: strength', ['abc', 'abcdefghijkl', 'abcdefghijK1', 'abcdefghijklmnop', 'correct horse battery staple'].map(M.passStrength), [0, 1, 3, 3, 4]);
  // the lengths measured with rclone 1.75.2 (the same formula as cloud_pure.c, tested there too)
  eq('crypt: name lengths', [M.cryptNameLen('base32', 100), M.cryptNameLen('base32', 143), M.cryptNameLen('base64', 175), M.cryptNameLen('base32768', 143)], [180, 231, 235, 231]);
  eq('crypt: longest names', [M.cryptNameMax('base32'), M.cryptNameMax('base64'), M.cryptNameMax('base32768')], [143, 175, 143]);
  eq('crypt: a name fits by its UTF-8 bytes', [M.cryptNameFits('a'.repeat(143)), M.cryptNameFits('a'.repeat(144)), M.cryptNameFits('日'.repeat(47)), M.cryptNameFits('日'.repeat(48))], [true, false, true, false]);
  eq('crypt: off with its account', M.offLine({ ...c, disabled: true, offReason: 'parentOff' }).key, 'cloud.off.reasonParent');
  const d = M.accountDetails(c, [], accs);
  eq('crypt: Details say where and how names are kept, never a key', d.filter((r) => r.label.startsWith('cloud.crypt')).map((r) => [r.label, r.value || r.key]),
    [['cloud.crypt.details.stored', 'Work › Encrypted'], ['cloud.crypt.details.names', 'cloud.crypt.names.standard']]);
  eq('crypt: no link in the menu', M.cloudMenu([c.mount + '/a.txt'], { single: true, linksSupported: c.linksSupported }).some((x) => x.id === 'copyLink'), false);
  const cat = JSON.parse(fs.readFileSync(path.join(root, 'assets/locales/en/cloud.json'), 'utf8'));
  const errs = JSON.parse(fs.readFileSync(path.join(root, 'assets/locales/en/errors.json'), 'utf8'));
  const keys = ['off.reasonParent', ...Object.values(M.CRYPT_NAMES).map((k) => k.slice(6)), 'crypt.details.names', 'crypt.details.stored', 'crypt.defaultName',
    ...[0, 1, 2, 3, 4].map((i) => `crypt.strength.${i}`), ...Object.keys(M.CRYPT_NAMES).map((k) => `crypt.namesHelp.${k}`)];
  eq('crypt: every text the model and the sheet name is in the catalog', keys.filter((k) => !(k in cat)), []);
  eq('crypt: every error code lord-server answers is in errors.json', ['cloud.kitBad', 'cloud.kitTooBig', 'cloud.kitNoAccount', 'cloud.kitWrongKey', 'cloud.kitCantVerify', 'cloud.kitFolderMissing', 'cloud.kitWrongProvider', 'cloud.kitGone', 'cloud.personOnly', 'cloud.parentDown', 'cloud.cryptNotEmpty', 'cloud.cryptExisting', 'cloud.cryptWeak', 'cloud.cryptCantLook',
    'cloud.cryptCantMake', 'cloud.kitFirst', 'cloud.kitFailed', 'cloud.kitProtected', 'cloud.kitInCloud', 'cloud.draftGone', 'cloud.linkEncrypted'].filter((k) => !(k in errs)), []);
}

console.log(`cloud model: ${ok} checks ${process.exitCode ? 'with failures' : 'passed'}`);
