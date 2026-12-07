// wifi_model_test.mjs — Settings → Network → Wi-Fi's lists (apps/settings/wifimodel.js, GitHub #167).
//   node server/tests/wifi_model_test.mjs
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const here = path.dirname(fileURLToPath(import.meta.url));
const { wifiRows, markCurrent, currentOf, savedRows, utf8Length, hiddenError, connectArg, connectWords, HIDDEN_SECURITY, heldRadio, heldSavedRows } = await import(path.join(here, '../../apps/settings/wifimodel.js'));
const { wifiBars } = await import(path.join(here, '../../sdk/menubarmodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; console.log(`✗ ${name}: ${JSON.stringify(got)} ≠ ${JSON.stringify(want)}`); }
};
const net = (ssid, signal, extra) => ({ ssid, bssid: `b-${ssid}`, signal, security: 'wpa2', known: false, current: false, ...extra });

// the connected one first, whatever its signal; the rest strongest first
{
  const rows = wifiRows([net('Far', -80), net('Home', -82, { current: true, known: true }), net('Near', -40), net('Mid', -60)]);
  eq('connected first, then by signal', rows.map((r) => r.ssid), ['Home', 'Near', 'Mid', 'Far']);
  eq('connected one is current', currentOf(rows).ssid, 'Home');
}
eq('nothing connected: only by signal', wifiRows([net('A', -70), net('B', -50)]).map((r) => r.ssid), ['B', 'A']);
eq('two marked: only the first stays connected', wifiRows([net('A', -70, { current: true }), net('B', -50, { current: true })]).map((r) => [r.ssid, r.current]),
  [['A', true], ['B', false]]);
eq('an older lord-server (no "current"): by signal', wifiRows([{ ssid: 'A', signal: -70 }, { ssid: 'B', signal: -50 }]).map((r) => r.ssid), ['B', 'A']);
eq('no signal reading goes last', wifiRows([{ ssid: 'A' }, { ssid: 'B', signal: -90 }]).map((r) => r.ssid), ['B', 'A']);
eq('junk is dropped', wifiRows([null, { signal: 3 }, net('A', -50)]).map((r) => r.ssid), ['A']);
eq('not a list', wifiRows(undefined), []);
eq('no connected network', currentOf(wifiRows([net('A', -50)])), null);

// events: "net wifi <if> connected <ssid>" / "disconnected"
{
  const rows = wifiRows([net('Home', -82, { current: true }), net('Near', -40)]);
  const moved = markCurrent(rows, 'Near');
  eq('connected to another: it moves first', moved.map((r) => [r.ssid, r.current]), [['Near', true], ['Home', false]]);
  const off = markCurrent(moved, null);
  eq('disconnected: none is current', off.map((r) => [r.ssid, r.current]), [['Near', false], ['Home', false]]);
  eq('an SSID the scan has not seen: none is current', markCurrent(rows, 'Elsewhere').some((r) => r.current), false);
  eq('an empty SSID is no network', markCurrent(rows, '').some((r) => r.current), false);
}

// saved networks: connected, then in range, then the rest, each by name
{
  const found = wifiRows([net('Cafe', -60), net('Home', -70, { current: true })]);
  const known = [{ ssid: 'Office', security: 'psk' }, { ssid: 'Cafe', security: 'psk' }, { ssid: 'Home', security: 'psk' }, { ssid: 'Airport', security: 'open' }, { ssid: '' }, null];
  const rows = savedRows(known, found);
  eq('saved: order', rows.map((r) => r.ssid), ['Home', 'Cafe', 'Airport', 'Office']);
  eq('saved: flags', rows.map((r) => [r.current, r.inRange]), [[true, true], [false, true], [false, false], [false, false]]);
  eq('saved: keeps the security', rows[2].security, 'open');
  eq('saved: before any scan', savedRows([{ ssid: 'B' }, { ssid: 'A' }], []).map((r) => [r.ssid, r.inRange, r.current]), [['A', false, false], ['B', false, false]]);
}

// the bars are the Control Center's (sdk/menubarmodel.js wifiBars)
eq('bars', [-40, -60, -70, -85, undefined].map(wifiBars), [4, 3, 2, 1, 4]);

// "Join hidden network…" (0.8.9.6.3): the SSID is 1–32 bytes, the password fits the security (server/src/net/wifi.c)
eq('utf8 bytes', [utf8Length('Casa'), utf8Length('café'), utf8Length('日本'), utf8Length('📶')], [4, 5, 6, 4]);
const hf = (ssid, security, password) => hiddenError({ ssid, security, password });
eq('ok wpa2', hf('Office', 'wpa2', 'hunter2222'), null);
eq('ok open, password ignored', hf('Cafe', 'open', ''), null);
eq('ok wpa3 long password', hf('Lab', 'wpa3', 'x'.repeat(128)), null);
eq('ok 32 bytes', hf('a'.repeat(32), 'wpa2-wpa3', 'hunter2222'), null);
eq('ssid empty', hf('', 'wpa2', 'hunter2222'), 'network.wifi.errSsidEmpty');
eq('ssid 33 bytes', hf('a'.repeat(33), 'wpa2', 'hunter2222'), 'network.wifi.errSsidLong');
eq('ssid 11 accented letters = 33 bytes', hf('é'.repeat(16) + 'a', 'wpa2', 'hunter2222'), 'network.wifi.errSsidLong');
eq('ssid 16 accented = 32 bytes ok', hf('é'.repeat(16), 'wpa2', 'hunter2222'), null);
eq('ssid with a line break', hf('a\nb', 'wpa2', 'hunter2222'), 'network.wifi.errSsidChars');
eq('ssid not a string', hiddenError({ ssid: 7, security: 'wpa2', password: 'hunter2222' }), 'network.wifi.errSsidEmpty');
eq('unknown security', hf('Office', 'wep', 'hunter2222'), 'network.wifi.errSecurity');
eq('no form', hiddenError(null), 'network.wifi.errSsidEmpty');
eq('password short', hf('Office', 'wpa2', 'short'), 'network.wifi.errPassShort');
eq('password missing', hf('Office', 'wpa3', undefined), 'network.wifi.errPassShort');
eq('wpa2 password 64', hf('Office', 'wpa2', 'x'.repeat(64)), 'network.wifi.errPassLong');
eq('mixed password 64', hf('Office', 'wpa2-wpa3', 'x'.repeat(64)), 'network.wifi.errPassLong');
eq('wpa3 password 129', hf('Office', 'wpa3', 'x'.repeat(129)), 'network.wifi.errPassLong');
eq('password control char', hf('Office', 'wpa2', 'hunter\u00012222'), 'network.wifi.errPassChars');
eq('choices', HIDDEN_SECURITY, ['open', 'wpa2', 'wpa3', 'wpa2-wpa3']);
eq('arg as before', connectArg('wlan0', 'Home', 'pw123456'), 'wlan0\nHome\npw123456');
eq('arg no password', connectArg('wlan0', 'Home'), 'wlan0\nHome\n');
eq('arg hidden', connectArg('wlan0', 'Lab', 'pw123456', { hidden: true, security: 'wpa3' }), 'wlan0\nLab\npw123456\nhidden security=wpa3');
eq('arg hidden open', connectArg('wlan0', 'Cafe', '', { hidden: true, security: 'open' }), 'wlan0\nCafe\n\nhidden security=open');
eq('arg hidden, saved key', connectArg('wlan0', 'Lab', '', { hidden: true }), 'wlan0\nLab\n\nhidden');
eq('arg unknown security dropped', connectArg('wlan0', 'Lab', 'pw123456', { security: 'wep' }), 'wlan0\nLab\npw123456');
eq('saved hidden keeps its mark, never in range', savedRows([{ ssid: 'Lab', security: 'psk', hidden: true }], [net('Lab', -50)])
  .map((r) => [r.ssid, r.hidden, r.inRange]), [['Lab', true, true]]);

// a password typed into a secret field: lord-server's word about it stands in for the text (lord.secret.check 'wifi')
eq('hidden: the field says ok', hiddenError({ ssid: 'Oculta', security: 'wpa2' }, 'ok'), null);
eq('hidden: the field says short', hiddenError({ ssid: 'Oculta', security: 'wpa2' }, 'short'), 'network.wifi.errPassShort');
eq('hidden: the field says long', hiddenError({ ssid: 'Oculta', security: 'wpa3' }, 'long'), 'network.wifi.errPassLong');
eq('hidden: the field says chars', hiddenError({ ssid: 'Oculta', security: 'wpa2' }, 'chars'), 'network.wifi.errPassChars');
eq('hidden: any other word is not a yes', hiddenError({ ssid: 'Oculta', security: 'wpa2' }, 'bad'), 'network.wifi.errSecurity');
eq('hidden: the name is checked first, and an open network asks nothing of the field', [hiddenError({ ssid: '', security: 'wpa2' }, 'ok'), hiddenError({ ssid: 'Oculta', security: 'open' }, 'short')], ['network.wifi.errSsidEmpty', null]);
eq('the request\'s fourth line alone', [connectWords({ hidden: true, security: 'wpa2' }), connectWords({ hidden: true }), connectWords(null), connectWords({ security: 'wpa3' })], ['hidden security=wpa2', 'hidden', '', 'security=wpa3']);

// issue #350: a radio ifupdown holds is shown as the kernel sees it, read-only, never "not in range"
const sameer = { name: 'wlp13s0', type: 'wifi', managed: 'system', manager: 'ifupdown', up: true, carrier: true, ssid: 'Sameer', signal: -14,
  addresses: [{ family: 4, address: '10.142.81.58', prefix: 24, scope: 'global' }, { family: 6, address: 'fe80::1', prefix: 64, scope: 'link' }] };
eq('held: what the kernel says', heldRadio(sameer), { name: 'wlp13s0', manager: 'ifupdown', ssid: 'Sameer', ipv4: ['10.142.81.58/24'], signal: -14 });
eq('held: not joined, no signal claimed', heldRadio({ ...sameer, ssid: undefined, addresses: [] }), { name: 'wlp13s0', manager: 'ifupdown', ssid: null, ipv4: [], signal: null });
eq('held: a radio that is down has no network', heldRadio({ ...sameer, up: false }).ssid, null);
eq('held: an impossible level is not shown', [heldRadio({ ...sameer, signal: 0 }).signal, heldRadio({ ...sameer, signal: -14.5 }).signal, heldRadio({ ...sameer, signal: '-14' }).signal], [null, null, null]);
eq('LordOS\'s own radio is not held', [heldRadio({ ...sameer, managed: 'lordos' }), heldRadio({ ...sameer, managed: 'none' }), heldRadio(null)], [null, null, null]);
eq('a scan refused as held (an older state without managed): held, by the manager it named',
  heldRadio({ ...sameer, managed: 'none', manager: '' }, 'ifupdown').manager, 'ifupdown');
eq('a scan refused naming an unknown manager: held, no name', heldRadio({ ...sameer, managed: 'none' }, 'toString').manager, '');
eq('held by wpa_supplicant', heldRadio({ ...sameer, manager: 'wpa_supplicant' }).manager, 'wpa_supplicant');
eq('saved while held: the one the card is on first, none claimed in or out of range',
  heldSavedRows([{ ssid: 'Zeta', security: 'psk' }, { ssid: 'Sameer', security: 'psk' }, { ssid: 'Alfa', security: 'open' }], 'Sameer')
    .map((r) => [r.ssid, r.current, r.inRange]), [['Sameer', true, null], ['Alfa', false, null], ['Zeta', false, null]]);
eq('saved while held, not joined', heldSavedRows([{ ssid: 'B' }, { ssid: 'A' }, null, { ssid: '' }], null).map((r) => [r.ssid, r.current]), [['A', false], ['B', false]]);
console.log(`wifi-model-test: ${n - bad}/${n} ok`);
process.exit(bad ? 1 : 0);
