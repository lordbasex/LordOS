// Settings → Network: interfaces, Wi-Fi and VPN (our own WireGuard, OpenVPN). Reads the state without root
// (lord.net, netlink) and makes changes through the administration helper (net-* actions). See docs/NETWORK.md.
import {
  View, Text, useTheme, useLocale, formatNumber, Button, Toggle, Segmented, TextInput, PasswordField, usePassword,
  admin, fs, formatBytes, keyring, AutofillButton, spacing, typeScale, errorText, statusText,
  ToolbarButton, MenuButton, openUrl, FilePicker, WindowSheet, SignalGlyph, wifiBars, netModel,
} from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { Stack, Section, SettingRow, ValueRow, FieldRow, Badge, Note, Message, Actions, StatusDot, tint } from './ui.jsx';
import { pemBlock, PEM_CERT, PEM_KEY, formFromConfig, configLines, fingerprint } from './vpnform.js';
import { wifiRows, markCurrent, savedRows, hiddenError, connectArg, connectWords, HIDDEN_SECURITY, heldRadio, heldSavedRows } from './wifimodel.js';

// VPN interfaces (WireGuard, OpenVPN, IPsec, PPTP, OpenConnect, Fortinet): shown under VPN.
const isVpnIf = (i) => ['wireguard', 'tun', 'xfrm', 'ppp'].includes(i.type) || /^(wg|ovpn|ips|ppp|oc|fvpn)-/.test(i.name);
const has = () => typeof lord.net !== 'undefined';

// Reread when the kernel notifies (link/addr/route), and every 2 s for the traffic.
let netGen = 0;
const netSubs = new Set();
globalThis.__lordNet = () => { netGen++; for (const fn of netSubs) fn(netGen); };
function useNet(intervalMs = 2000) {
  const [, setG] = useState(0);
  useEffect(() => {
    const fn = (g) => setG(g);
    netSubs.add(fn);
    const id = setInterval(() => setG((g) => g + 1), intervalMs);
    return () => { netSubs.delete(fn); clearInterval(id); };
  }, []);
  return has() ? { ifs: lord.net.interfaces(), routes: lord.net.routes(), dns: lord.net.dns() } : { ifs: [], routes: [], dns: { servers: [] } };
}

// Notices from the network processes (DHCP, Wi-Fi, VPN) to show status. The tokens are English and
// stable ("net vpn <name> connected"); an "error" carries a code line (server/src/errcode.h) or a
// program's own output, both shown with errorText().
const events = [];
const eventSubs = new Set();
admin.onEvent((text) => {
  if (!text.startsWith('net ')) return;
  vpnPromptEvent(text);
  events.push(text);
  if (events.length > 50) events.shift();
  for (const fn of eventSubs) fn(text);
});

// Fortinet: the two things lord-netd may ask the person while connecting (server/src/net/vpnproc.c).
//   net vpn <name> sso <url>              single sign-on: open the organization's sign-in page and wait
//   net vpn <name> untrusted-cert {json}  the server's certificate couldn't be verified: trust it?
// Kept here (not in a page's state) so they survive switching pages. Only the session that asked to
// connect opens the browser (events reach every session); the others show the waiting state with
// a button to open the page.
const SSO_MINUTES = 5;
const SSO_URL = /^https:\/\/[A-Za-z0-9.-]+:\d{1,5}\/remote\/saml\/start\?redirect=1$/;
const vpnPrompts = { sso: null, cert: null };        // sso: { name, url, since, opened } · cert: { name, sha256, subject, issuer, changed }
const connectingHere = new Set();
const vpnGateway = {};                                // name → "host:port" of the server that answered (several can be set)
function vpnPromptEvent(text) {
  const m = /^net vpn (\S+) (\S+)\s?(.*)$/.exec(text);
  if (!m) return;
  const [, name, what, rest] = m;
  if (what === 'sso' && SSO_URL.test(rest)) {
    const mine = connectingHere.has(name);
    vpnPrompts.sso = { name, url: rest, since: Date.now(), opened: mine && openUrl(rest) };
  } else if (what === 'untrusted-cert') {
    try {
      const j = JSON.parse(rest);
      if (/^[0-9a-f]{64}$/.test(j.sha256)) {
        vpnPrompts.cert = { name, sha256: j.sha256, subject: String(j.subject || ''), issuer: String(j.issuer || ''), changed: !!j.changed, gateway: String(j.gateway || '') };
      }
    } catch (e) { /* not ours */ }
    if (vpnPrompts.sso?.name === name) vpnPrompts.sso = null;
  } else if (what === 'gateway' && /^[A-Za-z0-9.-]+:\d{1,5}$/.test(rest)) {
    vpnGateway[name] = rest;
  } else if (['connected', 'disconnected', 'error', 'auth-failed'].includes(what)) {
    if (vpnPrompts.sso?.name === name) vpnPrompts.sso = null;
    if (what !== 'disconnected') connectingHere.delete(name);
  }
}

function useNetEvent(fn) { useEffect(() => { eventSubs.add(fn); return () => eventSubs.delete(fn); }, []); }

// The OK reply is a status code line (t('status.<code>')) unless the caller has its own text.
const run = (setMsg, action, arg, okText) => admin.run(action, arg, undefined, { quiet: true }).then(
  (r) => { setMsg({ ok: true, text: okText || statusText(r) }); return r; },
  (e) => { setMsg({ ok: false, text: e.message }); return null; });

// A request lord-server built and sent itself from a secret field (lord.net.wifiConnect and the like, docs/
// TEXT-INPUT-SECRET.md): its id; the answer is shown as run's.
const sent = (setMsg, id, action, okText) => admin.sent(id, action).then(
  (r) => { setMsg({ ok: true, text: okText || statusText(r) }); return r; },
  (e) => { setMsg({ ok: false, text: e.message }); return null; });

const TYPES = ['ethernet', 'wifi', 'wireguard', 'tun', 'bridge', 'veth', 'vlan', 'bond', 'dummy'];
const typeLabel = (type, tr) => (TYPES.includes(type) ? tr(`network.type.${type}`) : type);

// who holds an interface the system manages, and what handing it over does (sdk/netmodel.js; issues #325, #350)
const { ifManagerName: managerName, ifManagedHint: managedHint } = netModel;

const statusOf = (i, tr) => (!i.up ? tr('network.status.off') : !i.carrier && i.type !== 'wireguard' && i.type !== 'tun' ? tr('network.status.noCable')
  : i.addresses.some((a) => a.scope === 'global') ? tr('network.status.connected') : tr('network.status.noAddress'));
const dotColor = (i) => (!i.up ? tint.off : i.addresses.some((a) => a.scope === 'global') ? tint.ok : tint.warn);

// ---- one interface ----

// under: below the Wi-Fi networks, whose page already offers the hand-over of a card that the system holds
function InterfacePage({ name, net, under = false }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const i = net.ifs.find((x) => x.name === name);
  const [msg, setMsg] = useState(null);
  const saved = has() ? lord.net.config(name) : null;
  const [form, setForm] = useState(null);
  useEffect(() => { setMsg(null); setForm(null); }, [name]);
  if (!i) return <Note>{tr('network.gone', { name })}</Note>;
  const gw = net.routes.find((r) => r.dst === 'default' && r.dev === name);
  const isAdmin = admin.available();
  const sys = i.managed === 'system';
  const f = form || { method: saved?.method || 'dhcp', address: saved?.addresses?.[0] || '', gateway: saved?.gateway || '', dns: (saved?.dns || []).join(' ') };
  const apply = () => {
    const lines = [name, `method=${f.method}`];
    if (f.method === 'static') {
      if (f.address) lines.push(`address=${f.address.trim()}`);
      if (f.gateway) lines.push(`gateway=${f.gateway.trim()}`);
      for (const d of f.dns.split(/[\s,]+/).filter(Boolean)) lines.push(`dns=${d}`);
    }
    run(setMsg, 'net-config', lines.join('\n'), tr('network.applied')).then(() => setForm(null));
  };
  const field = { flex: 1 };
  return (
    <Stack>
      <Section>
        <SettingRow minHeight={52} icon={<Badge glyph={i.type === 'wifi' ? '◠' : '⇅'} color={i.up ? '#0a84ff' : tint.off} size={32} />}
          label={name} labelStyle={{ fontWeight: 600 }} hint={`${typeLabel(i.type, tr)} · ${statusOf(i, tr)}`}>
          <StatusDot color={dotColor(i)} />
          {!sys && isAdmin && <Toggle small pending on={i.up} onChange={(on) => run(setMsg, on ? 'net-up' : 'net-down', name)} />}
        </SettingRow>
      </Section>
      <Message msg={msg} />
      <Section>
        {i.addresses.filter((a) => a.scope !== 'host').map((a) => (
          <ValueRow key={`${a.address}/${a.prefix}`} label={a.family === 4 ? 'IPv4' : 'IPv6'} value={`${a.address}/${a.prefix}${a.dynamic ? ` · ${tr('network.dynamic')}` : ''}`} />
        ))}
        {gw && <ValueRow label={tr('network.gateway')} value={gw.gateway} />}
        {gw && net.dns.servers.length > 0 && <ValueRow label="DNS" value={net.dns.servers.join(', ')} />}
        {i.mac && i.type !== 'wireguard' && <ValueRow label="MAC" value={i.mac} />}
        <ValueRow label={tr('network.traffic')} value={tr('network.trafficValue', { rx: formatBytes(i.rxBytes), tx: formatBytes(i.txBytes) })} />
      </Section>
      {sys && under ? null : sys ? (
        <Section title={tr('network.config')} footer={tr(`network.${managedHint(i)}`, { manager: managerName(i), name })}>
          {isAdmin && <SettingRow label={tr('network.manage')}><Button small final label={tr('network.manage')} onClick={() => run(setMsg, 'net-manage', name, tr('network.managedNow'))} /></SettingRow>}
        </Section>
      ) : i.type === 'wireguard' || i.type === 'tun' ? (
        <Section title={tr('network.config')} footer={tr('network.vpnInterface')} />
      ) : (
        <View style={{ gap: spacing.m }}>
          <Section title={tr('network.config')} footer={!isAdmin ? tr('network.needAdmin') : ''}>
            <SettingRow label={tr('network.method')}>
              <Segmented small value={f.method} onChange={(method) => setForm({ ...f, method })}
                options={[['dhcp', tr('network.dhcp')], ['static', tr('network.static')], ['off', tr('network.off')]]} />
            </SettingRow>
            {f.method === 'static' && <FieldRow label={tr('network.address')}><TextInput spellCheck={false} value={f.address} onChange={(address) => setForm({ ...f, address })} placeholder="192.168.1.20/24" style={field} /></FieldRow>}
            {f.method === 'static' && <FieldRow label={tr('network.gateway')}><TextInput value={f.gateway} onChange={(gateway) => setForm({ ...f, gateway })} placeholder="192.168.1.1" style={field} /></FieldRow>}
            {f.method === 'static' && <FieldRow label="DNS"><TextInput spellCheck={false} value={f.dns} onChange={(dns) => setForm({ ...f, dns })} placeholder="1.1.1.1 9.9.9.9" style={field} /></FieldRow>}
          </Section>
          <Actions>
            {i.managed === 'lordos' && isAdmin && saved && <Button final label={tr('network.unmanage')} onClick={() => run(setMsg, 'net-unmanage', name)} />}
            <Button primary label={tr('network.apply')} disabled={!isAdmin} onClick={() => isAdmin && apply()} />
          </Actions>
        </View>
      )}
    </Stack>
  );
}

// ---- Wi-Fi ----
// GitHub #167: the network LordOS is connected to comes first in "Available Wi-Fi networks" (net-wifi-scan marks it
// "current" from wpa_supplicant's STATUS), named "Connected" and with its own Disconnect button; the signal is the
// Control Center's bars (SignalGlyph, wifiBars). Saved networks say which is connected or in range, join one in range
// and forget any. The order is wifimodel.js's.
// "Join hidden network…" (0.8.9.6.3) joins a network that doesn't broadcast its name: the person types the name, picks
// the security and types the password; net-wifi-connect gets a fourth line ("hidden security=…", wifimodel.js
// connectArg) that lord-netd validates again (wifi_parse_opts). A saved hidden network is marked as such and always
// offers Connect, since a scan never shows its name.
// A radio another manager holds (issue #350: ifupdown's, from the Debian installer) is never scanned or joined from
// here: LordOS's wpa_supplicant would fight the system's for the card, and DHCP on it is the system's. The page shows
// what the kernel says the card is doing (wifimodel.js heldRadio: nl80211's SSID, the addresses) and offers the same
// hand-over as the interface's own page.
const SEC_LABEL = { open: 'network.wifi.secNone', wpa2: 'network.wifi.secWpa2', wpa3: 'network.wifi.secWpa3', 'wpa2-wpa3': 'network.wifi.secMixed' };

function WifiPage({ net }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const radios = net.ifs.filter((i) => i.type === 'wifi');
  const [dev, setDev] = useState(radios[0]?.name || '');
  const devRef = useRef(dev);
  devRef.current = dev;
  const [list, setList] = useState([]);
  const [scanning, setScanning] = useState(false);
  const [pick, setPick] = useState(null);
  // the passwords are typed into secret fields when they can be (PasswordField): lord-server keeps the password in the
  // keyring and builds net-wifi-connect itself (lord.net.wifiConnect); it never is in JavaScript
  const pass = usePassword();
  const hpass = usePassword();
  const [msg, setMsg] = useState(null);
  const [hidden, setHidden] = useState(null);         // "Join hidden network…": { ssid, security } while open (its password: hpass)
  // a scan refused because the system holds the card (an older state that didn't say so): the manager it named
  const [scanHeld, setScanHeld] = useState(null);
  const known = has() ? lord.net.wifiKnown() : [];
  const radio = radios.find((r) => r.name === dev) || null;
  const held = heldRadio(radio, scanHeld);
  const sysHeld = radio?.managed === 'system';
  const scan = () => {
    if (!dev || sysHeld) return;
    setScanning(true);
    const found = [];
    admin.run('net-wifi-scan', dev, (line) => { try { found.push(JSON.parse(line)); } catch (e) { /* text */ } }, { quiet: true })
      .then(() => { setScanHeld(null); setList(wifiRows(found)); }, (e) => {
        if (e.code === 'net.systemManaged') { setScanHeld(String(e.params?.manager || '')); setList([]); } else setMsg({ ok: false, text: e.message });
      })
      .finally(() => setScanning(false));
  };
  // again when the radio changes hands (after "Hand over to LordOS" it is LordOS's: scan at once)
  useEffect(() => { setScanHeld(null); setList([]); scan(); }, [dev, sysHeld]);
  useNetEvent((text) => {
    const m = /^net wifi (\S+) (connected|disconnected|wrong-key|no-sae)\s?(.*)$/.exec(text);
    if (!m || m[1] !== devRef.current) return;
    if (m[2] === 'connected') { setMsg({ ok: true, text: tr('network.wifi.connected', { ssid: m[3] }) }); setList((l) => markCurrent(l, m[3])); }
    else if (m[2] === 'disconnected') setList((l) => markCurrent(l, null));
    else if (m[2] === 'wrong-key') setMsg({ ok: false, text: tr('network.wifi.wrongKey') });
    else if (m[2] === 'no-sae') setMsg({ ok: false, text: tr('network.wifi.noSae') });
  });
  if (!radios.length) return <Stack><Section title={tr('network.wifi.available')} footer={tr('network.wifi.none')} /></Stack>;
  // password: its text ('' for none), or a password field's holder (usePassword)
  const connect = (n, password, opts) => {
    setPick(null);
    const okText = tr('network.wifi.connecting', { ssid: n.ssid });
    if (password && typeof password === 'object') {
      const f = password;
      if (f.native) return sent(setMsg, lord.net.wifiConnect(dev, n.ssid, f.take(), connectWords(opts)), 'net-wifi-connect', okText);
      password = f.text;
      f.clear();
    }
    pass.clear();
    // the password also goes to the session keyring (Passwords → Session keyring; docs/PASSWORDS.md)
    if (password && n.ssid) keyring.set('settings', { service: `wifi:${n.ssid}`, secret: password, label: `Wi-Fi ${n.ssid}` }).catch(() => {});
    return run(setMsg, 'net-wifi-connect', connectArg(dev, n.ssid, password, opts), okText);
  };
  const joinHidden = () => {
    const open = hidden.security === 'open';
    // a secret field's password is checked by lord-server (the same rule: lord.secret.check 'wifi')
    const err = hpass.native && !open ? hiddenError(hidden, hpass.wifi(hidden.security)) : hiddenError({ ...hidden, password: hpass.text });
    if (err) { setMsg({ ok: false, text: tr(err) }); return; }
    const { ssid, security } = hidden;
    setHidden(null);
    if (open) hpass.clear();
    connect({ ssid }, open ? '' : hpass, { hidden: true, security });
  };
  const disconnect = () => run(setMsg, 'net-wifi-disconnect', dev).then((r) => { if (r) setList((l) => markCurrent(l, null)); });
  const forget = (ssid) => run(setMsg, 'net-wifi-forget', ssid).then((r) => { if (r) setList((l) => l.map((n) => (n.ssid === ssid ? { ...n, known: false } : n))); });
  // A secured network saved as open (one an older version overwrote, GitHub #124) asks for its
  // password again instead of joining without one.
  const savedOpen = (n) => known.some((k) => k.ssid === n.ssid && k.security === 'open');
  const join = (n) => {
    if (!n || n.current) return;
    if (n.security === 'open' || (n.known && !savedOpen(n))) connect(n, '');
    else { pass.clear(); setPick(n); }
  };
  const dim = { fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap' };
  if (held) {
    const mgr = { manager: held.manager || 'networkd' };
    const mname = managerName(mgr);
    const heldSaved = heldSavedRows(known, held.ssid);
    return (
      <Stack>
        {radios.length > 1 && (
          <Section accessory={<Segmented small value={dev} onChange={setDev} options={radios.map((r) => [r.name, r.name])} />} />
        )}
        <Section title={tr('network.wifi.heldTitle', { name: held.name, manager: mname })}
          footer={tr(`network.${managedHint(mgr)}`, { manager: mname, name: held.name })}>
          <ValueRow label={tr('network.wifi.network')} value={held.ssid || tr('network.wifi.notJoined')} />
          {held.ipv4.map((a) => <ValueRow key={a} label="IPv4" value={a} />)}
          {held.signal != null && <ValueRow label={tr('network.wifi.signal')} value={`${held.signal} dBm`} />}
          {admin.available() && (
            <SettingRow label={tr('network.manage')}>
              <Button small final label={tr('network.manage')} onClick={() => run(setMsg, 'net-manage', held.name).then((r) => { if (r) setScanHeld(null); })} />
            </SettingRow>
          )}
        </Section>
        <Note>{tr('network.wifi.heldNote', { name: held.name, manager: mname })}</Note>
        <Message msg={msg} />
        {heldSaved.length > 0 && (
          <Section title={tr('network.wifi.known')}>
            {heldSaved.map((k) => (
              <SettingRow key={k.ssid} label={k.current ? tr('network.wifi.currentLabel', { ssid: k.ssid }) : k.ssid}
                labelStyle={k.current ? { fontWeight: 600 } : undefined}>
                {k.hidden ? <Text style={dim}>{tr('network.wifi.hiddenTag')}</Text> : null}
                {admin.available() ? <Button small final label={tr('network.wifi.forget')} onClick={() => forget(k.ssid)} /> : null}
              </SettingRow>
            ))}
          </Section>
        )}
      </Stack>
    );
  }
  const saved = savedRows(known, list);
  return (
    <Stack>
      <Section title={tr('network.wifi.available')} accessory={(
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>
          {radios.length > 1 && <Segmented small value={dev} onChange={setDev} options={radios.map((r) => [r.name, r.name])} />}
          <Button small label={scanning ? tr('network.wifi.scanning') : tr('network.wifi.scan')} onClick={() => !scanning && scan()} />
        </View>
      )}>
        {list.length === 0 ? <SettingRow label={scanning ? tr('network.wifi.scanning') : tr('network.wifi.noNetworks')} labelStyle={{ color: t.textDim }} /> : null}
        {list.map((n, idx) => (
          <View key={`${n.bssid}${idx}`}>
            <SettingRow onClick={() => join(n)} handsFinal={!n.current && (n.security === 'open' || (n.known && !savedOpen(n)))}
              icon={<View style={{ width: 30, alignItems: 'center' }}><SignalGlyph color={n.current ? t.accent : t.text} size={16} level={wifiBars(n.signal)} /></View>}
              label={n.current ? tr('network.wifi.currentLabel', { ssid: n.ssid }) : n.ssid || tr('network.wifi.hidden')}
              labelStyle={{ whiteSpace: 'nowrap', overflow: 'hidden', ...(n.current ? { fontWeight: 600 } : null) }}>
              {n.current && admin.available() ? <Button small final label={tr('network.wifi.disconnect')} onClick={disconnect} /> : null}
              {n.known && !n.current ? <Text style={dim}>{tr('network.wifi.saved')}</Text> : null}
              <Text style={dim}>{n.security === 'open' ? tr('network.wifi.open') : n.security.toUpperCase()}</Text>
              <Text style={{ ...dim, width: 64, textAlign: 'end', direction: 'ltr' }}>{`${n.signal} dBm`}</Text>
            </SettingRow>
            {pick === n && (
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingBottom: spacing.m }}>
                <PasswordField field={pass} autoFocus placeholder={tr('network.wifi.password')} onSubmit={() => connect(n, pass)}
                  onCancel={() => setPick(null)} style={{ flex: 1 }} />
                <AutofillButton app="settings" service={`wifi:${n.ssid}`} ssid={n.ssid} field={pass} onFill={({ password, filled }) => { if (!filled) pass.setText(password || ''); }} />
                <Button primary label={tr('network.wifi.join')} onClick={() => connect(n, pass)} />
              </View>
            )}
          </View>
        ))}
        {admin.available() && !hidden ? (
          <SettingRow onClick={() => { setPick(null); hpass.clear(); setHidden({ ssid: '', security: 'wpa2-wpa3' }); }}
            icon={<View style={{ width: 30, alignItems: 'center' }}><Text style={{ fontSize: 16, color: t.textDim }}>+</Text></View>}
            label={tr('network.wifi.joinHidden')} labelStyle={{ color: t.accent }} />
        ) : null}
        {hidden ? (
          <View style={{ gap: spacing.s, paddingVertical: spacing.m }}>
            <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('network.wifi.hiddenTitle')}</Text>
            <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('network.wifi.hiddenHint')}</Text>
            <FieldRow label={tr('network.wifi.ssid')} width={300}>
              <TextInput spellCheck={false} autoFocus value={hidden.ssid} onChange={(ssid) => setHidden({ ...hidden, ssid: ssid.replace(/[\r\n]/g, '') })}
                onCancel={() => setHidden(null)} style={{ flex: 1 }} />
            </FieldRow>
            <FieldRow label={tr('network.wifi.security')} width={420}>
              <Segmented small value={hidden.security} onChange={(security) => setHidden({ ...hidden, security })}
                options={HIDDEN_SECURITY.map((k) => [k, tr(SEC_LABEL[k])])} />
            </FieldRow>
            {hidden.security !== 'open' ? (
              <FieldRow label={tr('network.wifi.password')} width={300}>
                <PasswordField field={hpass} onSubmit={joinHidden} onCancel={() => setHidden(null)} style={{ flex: 1 }} />
              </FieldRow>
            ) : null}
            <Actions>
              <Button label={tr('network.cancel')} onClick={() => setHidden(null)} />
              <Button primary label={tr('network.wifi.join')} onClick={joinHidden} />
            </Actions>
          </View>
        ) : null}
      </Section>
      <Message msg={msg} />
      {saved.length > 0 && (
        <Section title={tr('network.wifi.known')} footer={tr('network.wifi.knownFooter')}>
          {saved.map((k) => (
            <SettingRow key={k.ssid} label={k.current ? tr('network.wifi.currentLabel', { ssid: k.ssid }) : k.ssid}
              hint={k.current || k.inRange || k.hidden ? undefined : tr('network.wifi.notInRange')}
              labelStyle={k.current ? { fontWeight: 600 } : undefined}>
              {k.hidden ? <Text style={dim}>{tr('network.wifi.hiddenTag')}</Text> : null}
              {admin.available() && k.current ? <Button small final label={tr('network.wifi.disconnect')} onClick={disconnect} /> : null}
              {admin.available() && !k.current && k.inRange && !k.hidden ? <Button small final label={tr('network.wifi.connect')} onClick={() => join(list.find((n) => n.ssid === k.ssid))} /> : null}
              {admin.available() && !k.current && k.hidden ? <Button small final label={tr('network.wifi.connect')} onClick={() => connect({ ssid: k.ssid }, '', { hidden: true })} /> : null}
              {admin.available() ? <Button small final label={tr('network.wifi.forget')} onClick={() => forget(k.ssid)} /> : null}
            </SettingRow>
          ))}
        </Section>
      )}
    </Stack>
  );
}

// ---- VPN ----

// Configurations found in the home folder (Downloads, Documents, Desktop): seven folders listed off the main thread
// (fs.listAsync), each with every file it holds.
const VPN_DIRS = ['', 'Descargas', 'Downloads', 'Documentos', 'Documents', 'Escritorio', 'Desktop'];
function findVpnFiles() {
  const home = fs.home();
  return Promise.all(VPN_DIRS.map((dir) => fs.listAsync(dir ? `${home}/${dir}` : home).then((list) => list
    .filter((e) => !e.dir && /\.(conf|ovpn)$/i.test(e.name) && e.size < 256 * 1024)
    .map((e) => ({ rel: dir ? `${dir}/${e.name}` : e.name, name: e.name })), () => []))).then((lists) => lists.flat());
}

const cleanName = (s) => s.replace(/\.(conf|ovpn)$/i, '').replace(/[^A-Za-z0-9_-]/g, '-').slice(0, 24) || 'vpn';

const VPN_LABEL = { wireguard: 'WireGuard', openvpn: 'OpenVPN', ipsec: 'IPsec / IKEv2', pptp: 'PPTP', openconnect: 'Cisco AnyConnect', fortinet: 'Fortinet' };
const FILE_TYPES = ['wireguard', 'openvpn'];

// Form fields for each type (those that do not come in a file).
// [key, label, options, show(form), secret, optional, kind]
// kind: 'gateways' (more servers, one row each), 'certfiles' (client certificate and key, chosen with
// the file dialog), 'info' (a fixed line, nothing to send)
const FORM = {
  ipsec: [['server'], ['auth', null, ['eap', 'psk']], ['user', null, null, (f) => f.auth !== 'psk'], ['password', null, null, (f) => f.auth !== 'psk', true],
    ['psk', null, null, (f) => f.auth === 'psk', true], ['remote_id', null, null, null, false, true], ['routes', null, null, null, false, true]],
  pptp: [['server'], ['user'], ['password', null, null, null, true], ['routes', null, null, null, false, true]],
  openconnect: [['server'], ['protocol', null, ['anyconnect', 'gp', 'pulse']], ['user'], ['password', null, null, null, true],
    ['usergroup', null, null, null, false, true], ['servercert', null, null, null, false, true]],
  // Fortinet: user name and password, or single sign-on (the organization's sign-in page in the
  // browser; docs/NETWORK.md, "Fortinet with single sign-on")
  fortinet: [['host'], ['port', null, null, null, false, true], ['alt-hosts', null, null, null, false, true, 'gateways'],
    ['auth', null, ['password', 'sso']],
    ['user', null, null, (f) => f.auth !== 'sso'], ['password', null, null, (f) => f.auth !== 'sso', true],
    ['browser', null, null, (f) => f.auth === 'sso', false, true, 'info'],
    ['sso-port', null, null, (f) => f.auth === 'sso', false, true],
    ['client-cert', null, null, null, false, true, 'certfiles'],
    ['key-password', null, null, (f) => !!(f.cert || (f.hasFiles && !f.removeClientCert)), true, true],
    ['trusted-cert', null, null, null, false, true], ['routes', null, null, null, false, true], ['description', null, null, null, false, true]],
};
const FORM_DEFAULTS = { ipsec: { auth: 'eap' }, openconnect: { protocol: 'anyconnect' }, fortinet: { port: '443', auth: 'password' } };
const PLACEHOLDER = { 'sso-port': '8020' };



// The trash can of a row's Delete button, drawn (a lid and a body).
function TrashGlyph({ color }) {
  return (
    <View style={{ width: 12, height: 14, alignItems: 'center' }}>
      <View style={{ width: 4, height: 2, borderTopLeftRadius: 1, borderTopRightRadius: 1, backgroundColor: color }} />
      <View style={{ width: 12, height: 1.5, backgroundColor: color }} />
      <View style={{ width: 9, height: 9.5, marginTop: 1, borderBottomLeftRadius: 2, borderBottomRightRadius: 2, border: `1.5px solid ${color}`, borderTopWidth: 0,
        flexDirection: 'row', justifyContent: 'space-evenly', paddingTop: 1.5, paddingBottom: 1.5 }}>
        <View style={{ width: 1, backgroundColor: color }} />
        <View style={{ width: 1, backgroundColor: color }} />
      </View>
    </View>
  );
}

// edit: { name, type, values, secrets } (net-vpn-config) to change a saved VPN instead of adding one.
function VpnImport({ onDone, edit }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const types = has() && lord.net.vpnTypes ? lord.net.vpnTypes() : FILE_TYPES.map((type) => ({ type, available: true }));
  const [type, setType] = useState(edit ? edit.type : null);
  const [files, setFiles] = useState([]);
  useEffect(() => { let live = true; findVpnFiles().then((f) => { if (live) setFiles(f); }); return () => { live = false; }; }, []);
  const [file, setFile] = useState(null);
  const [name, setName] = useState(edit ? edit.name : '');
  const [form, setForm] = useState(edit ? formFromConfig(edit, FORM_DEFAULTS[edit.type]) : {});
  // the form's secrets are typed into secret fields when they can be (PasswordField): each one's line of the
  // configuration is left for lord-server to complete (configLines' secretKeys, lord.net.vpnSave)
  const sec = { password: usePassword(), psk: usePassword(), 'key-password': usePassword() };
  const secFilled = (k) => (sec[k] ? sec[k].filled && (sec[k].native || !!sec[k].text.trim()) : !!String(form[k] || '').trim());
  const [picking, setPicking] = useState(false);
  const [msg, setMsg] = useState(null);
  const [enabling, setEnabling] = useState(null);
  const [, setTick] = useState(0);
  const pick = (tp) => { setType(tp.type); setForm({ ...(FORM_DEFAULTS[tp.type] || {}) }); for (const f of Object.values(sec)) f.clear(); setFile(null); setMsg(null); setName(''); };
  const enable = (tp) => {
    setEnabling(tp.type);
    admin.run('net-vpn-enable', tp.type, undefined, { quiet: true }).then(
      () => { setMsg({ ok: true, text: tr('network.vpn.enabled', { name: VPN_LABEL[tp.type] }) }); setTick((x) => x + 1); },
      (e) => setMsg({ ok: false, text: e.message })).finally(() => setEnabling(null));
  };
  const kept = (k) => edit && edit.secrets.includes(k) && !(k === 'key-password' && form.cert);   // a saved secret the form doesn't show: kept if left empty
  // Client certificate: the certificate and its private key, PEM (one file with both, or two files).
  // Read here and sent to lord-netd, which keeps root-only copies (0600) for openfortivpn.
  const pickedCertFiles = (paths) => {
    setPicking(false);
    const list = [].concat(paths).filter(Boolean);
    if (!list.length) return;
    if (list.some((p) => /\.(p12|pfx)$/i.test(p))) { setMsg({ ok: false, text: tr('network.vpn.clientCertP12') }); return; }
    let cert = null, key = null;
    for (const p of list) {
      let text = '';
      try { text = fs.read(p); } catch (e) { setMsg({ ok: false, text: e.message }); return; }
      cert = cert || pemBlock(text, PEM_CERT);
      key = key || pemBlock(text, PEM_KEY);
    }
    if (!cert) { setMsg({ ok: false, text: tr('network.vpn.clientCertNoCert') }); return; }
    if (!key) { setMsg({ ok: false, text: tr('network.vpn.clientCertNoKey') }); return; }
    setMsg(null);
    setForm({ ...form, cert, key, certName: list.map((p) => fs.basename(p)).join(', '), removeClientCert: false });
  };
  const setGw = (i, v) => { const g = [...(form.gateways || [])]; g[i] = v.replace(/[\r\n, ]/g, ''); setForm({ ...form, gateways: g }); };
  const fieldFor = ([k, , options, , secret, , kind]) => {
    if (kind === 'info') return <Text style={{ fontSize: typeScale.body, color: t.textDim, textAlign: 'end' }}>{tr('network.vpn.defaultBrowser')}</Text>;
    if (kind === 'gateways') {
      return (
        <View style={{ flex: 1, gap: spacing.xs }}>
          {(form.gateways || []).map((g, i) => (
            <View key={i} style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.xs }}>
              <TextInput spellCheck={false} value={g} onChange={(v) => setGw(i, v)} placeholder={tr('network.vpn.serverPlaceholder')} style={field} />
              <ToolbarButton small icon="−" title={tr('network.vpn.removeServer')}
                onClick={() => setForm({ ...form, gateways: form.gateways.filter((_, j) => j !== i) })} />
            </View>
          ))}
          {(form.gateways || []).length < 4 && (
            <View style={{ flexDirection: 'row', justifyContent: 'flex-end' }}>
              <Button small label={`+ ${tr('network.vpn.addServer')}`} onClick={() => setForm({ ...form, gateways: [...(form.gateways || []), ''] })} />
            </View>
          )}
        </View>
      );
    }
    if (kind === 'certfiles') {
      const state = form.cert ? form.certName : form.hasFiles && !form.removeClientCert ? tr('network.vpn.clientCertSaved')
        : form.hasFiles ? tr('network.vpn.clientCertRemoved') : tr('network.vpn.clientCertNone');
      return (
        <View style={{ flex: 1, flexDirection: 'row', alignItems: 'center', justifyContent: 'flex-end', gap: spacing.s }}>
          <Text style={{ flexShrink: 1, fontSize: typeScale.callout, color: t.textDim, textAlign: 'end', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{state}</Text>
          {(form.cert || (form.hasFiles && !form.removeClientCert)) && (
            <Button small label={tr('network.vpn.clientCertRemove')} onClick={() => setForm({ ...form, cert: null, key: null, certName: null, removeClientCert: true })} />
          )}
          <Button small label={tr('network.vpn.chooseFiles')} onClick={() => setPicking(true)} />
        </View>
      );
    }
    if (options) return <Segmented small value={form[k]} onChange={(v) => setForm({ ...form, [k]: v })} options={options.map((o) => [o, tr(`network.vpn.opt.${o}`)])} />;
    if (secret && sec[k]) return <PasswordField field={sec[k]} placeholder={kept(k) ? tr('network.vpn.unchanged') : PLACEHOLDER[k] || ''} style={field} />;
    return <TextInput secure={secret} value={form[k] || ''} onChange={(v) => setForm({ ...form, [k]: v.replace(/[\r\n]/g, '') })}
      placeholder={kept(k) ? tr('network.vpn.unchanged') : PLACEHOLDER[k] || ''} style={field} />;
  };
  const doImport = () => {
    let config;
    const vpnName = edit ? edit.name : cleanName(name || (file ? file.name : type));
    if (FILE_TYPES.includes(type)) {
      try { config = type === 'openvpn' ? lord.net.prepareOvpn(`${fs.home()}/${file.rel}`) : fs.read(file.rel); } catch (e) { setMsg({ ok: false, text: e.message }); return; }
    } else {
      const fields = FORM[type].filter(([k, , , show]) => !show || show(form));
      const missing = fields.find(([k, , , , , optional]) => !optional && !kept(k) && !secFilled(k));
      if (missing) { setMsg({ ok: false, text: tr('network.vpn.missing', { field: tr(`network.vpn.field.${missing[0]}`) }) }); return; }
      const secrets = fields.filter(([k, , , , secret]) => secret && sec[k]).map(([k]) => k);
      const given = secrets.filter((k) => sec[k].native && sec[k].filled);
      if (given.length) {
        // their lines are places ("<key>="); lord-server writes each field's text there and sends the request
        const lines = configLines(fields, form, edit, given);
        const handles = Object.fromEntries(given.map((k) => [k, sec[k].take()]));
        const action = edit ? 'net-vpn-edit' : 'net-vpn-import';
        sent(setMsg, lord.net.vpnSave(edit ? 'edit' : 'import', type, vpnName, lines, handles), action, tr(edit ? 'network.vpn.saved' : 'network.vpn.imported')).then((r) => r != null && onDone());
        return;
      }
      // ordinary fields (or no secret typed): the text goes in the configuration, as before
      const texts = Object.fromEntries(secrets.map((k) => [k, sec[k].native ? '' : sec[k].text.replace(/[\r\n]/g, '')]));
      config = configLines(fields, { ...form, ...texts }, edit);
      for (const k of secrets) sec[k].clear();
    }
    if (edit) run(setMsg, 'net-vpn-edit', `${type}\n${vpnName}\n${config}`, tr('network.vpn.saved')).then((r) => r != null && onDone());
    else run(setMsg, 'net-vpn-import', `${type}\n${vpnName}\n${config}`, tr('network.vpn.imported')).then((r) => r != null && onDone());
  };
  const cur = types.find((x) => x.type === type);
  const files4 = files.filter((f) => (type === 'openvpn' ? /\.ovpn$/i : /\.conf$/i).test(f.rel));
  const field = { flex: 1 };
  return (
    <View style={{ gap: spacing.m }}>
      <Section title={edit ? tr('network.vpn.editTitle', { name: edit.name }) : tr('network.vpn.importTitle')}>
        {!edit && (
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.s, paddingVertical: spacing.m }}>
            {types.map((tp) => {
              const on = type === tp.type;
              return (
                <View key={tp.type} onClick={() => pick(tp)} style={{ minWidth: 112, minHeight: 44, justifyContent: 'center', paddingHorizontal: 10, paddingVertical: 7, borderRadius: 8, gap: 2,
                  backgroundColor: on ? t.accent : t.control }}>
                  <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: on ? '#fff' : t.text, textAlign: 'start' }}>{VPN_LABEL[tp.type] || tp.type}</Text>
                  {(tp.optional || tp.insecure) && <Text style={{ fontSize: 10, color: on ? '#fff' : tp.insecure ? tint.warn : t.textDim, textAlign: 'start' }}>
                    {tp.insecure ? tr('network.vpn.insecure') : tp.available ? tr('network.vpn.optionalOn') : tr('network.vpn.optionalOff')}</Text>}
                </View>
              );
            })}
          </View>
        )}
        {cur && cur.optional && !cur.available && (
          <SettingRow label={VPN_LABEL[cur.type]} hint={tr('network.vpn.enableHint', { name: VPN_LABEL[cur.type], pkg: cur.package })}>
            <Button small primary label={enabling ? tr('network.vpn.enabling') : tr('network.vpn.enable')} onClick={() => !enabling && admin.available() && enable(cur)} />
          </SettingRow>
        )}
        {cur && cur.available && FILE_TYPES.includes(type) && (
          <View style={{ gap: 2, paddingVertical: spacing.s }}>
            <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.35, marginBottom: spacing.xs, textAlign: 'start' }}>{tr('network.vpn.importHint')}</Text>
            {files4.map((f) => (
              <View key={f.rel} onClick={() => { setFile(f); setName(cleanName(f.name)); }} style={{ height: 26, justifyContent: 'center', paddingHorizontal: spacing.s, borderRadius: 6,
                backgroundColor: file === f ? t.accent : 'transparent' }}>
                <Text style={{ fontSize: typeScale.callout, color: file === f ? '#fff' : t.text, direction: 'ltr', textAlign: 'start' }}>{`~/${f.rel}`}</Text>
              </View>
            ))}
            {!files4.length && <Text style={{ fontSize: typeScale.callout, color: t.textDim, textAlign: 'start' }}>{tr('network.vpn.noFiles')}</Text>}
          </View>
        )}
        {cur && cur.available && FORM[type] ? FORM[type].filter(([, , , show]) => !show || show(form)).map((f) => {
          const [k, , options, , , optional, kind] = f;
          const hint = kind === 'certfiles' ? tr('network.vpn.clientCertHint') : kind === 'info' ? '' : optional || kept(k) ? tr('network.vpn.optional') : '';
          return (
            <FieldRow key={k} label={tr(`network.vpn.field.${k}`)} hint={hint} width={options || kind ? 320 : 260}>{fieldFor(f)}</FieldRow>
          );
        }) : null}
        {edit && type === 'fortinet' && (edit.trustedServers || []).length > 0 && (
          <FieldRow label={tr('network.vpn.trustedServers')} hint={edit.trustedServers.join(', ')} width={260}>
            {form.forgetCerts ? <Text style={{ fontSize: typeScale.callout, color: t.textDim, textAlign: 'end' }}>{tr('network.vpn.forgotten')}</Text>
              : <Button small label={tr('network.vpn.forget')} onClick={() => setForm({ ...form, forgetCerts: true })} />}
          </FieldRow>
        )}
        {cur && cur.available && type === 'fortinet' && form.auth === 'sso' && (
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.35, paddingVertical: spacing.s, textAlign: 'start' }}>{tr('network.vpn.ssoHint')}</Text>
        )}
        {cur && cur.available && (FORM[type] || file) && (
          <FieldRow label={tr('network.vpn.name')} width={260}>
            {edit ? <Text style={{ fontSize: typeScale.body, color: t.textDim, textAlign: 'end' }}>{edit.name}</Text>
              : <TextInput value={name} onChange={(v) => setName(v.replace(/[^A-Za-z0-9_-]/g, '').slice(0, 24))} placeholder={type} style={field} />}
          </FieldRow>
        )}
      </Section>
      {cur && cur.insecure && <Note tone="warn">{tr('network.vpn.pptpWarning')}</Note>}
      <Message msg={msg} />
      {picking ? (() => {
        // the system file dialog over this Settings window's content (like Sharing's key import)
        return (
          <WindowSheet>
            <View style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }}>
              <FilePicker multiple title={tr('network.vpn.clientCertPick')} filter={/\.(pem|crt|cer|key|p12|pfx)$/i} onClose={() => setPicking(false)} onPick={pickedCertFiles} />
            </View>
          </WindowSheet>
        );
      })() : null}
      <Actions>
        <Button label={edit ? tr('network.cancel') : tr('network.close')} onClick={onDone} />
        {cur && cur.available && (FORM[type] || file) && <Button primary label={edit ? tr('network.vpn.save') : tr('network.vpn.import')} onClick={doImport} />}
      </Actions>
    </View>
  );
}

// The server's certificate couldn't be verified (or changed): trust it, or not.
function CertPrompt({ cert, onTrust, onCancel }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const isAdmin = admin.available();
  const mono = { fontSize: typeScale.caption, color: t.text, direction: 'ltr', textAlign: 'start', fontFamily: 'monospace', lineHeight: 1.4 };
  return (
    <View style={{ gap: spacing.m }}>
      <Section title={cert.changed ? tr('network.vpn.certChangedTitle', { name: cert.name }) : tr('network.vpn.certTitle')}>
        <Text style={{ fontSize: typeScale.callout, color: t.text, lineHeight: 1.4, paddingVertical: spacing.s, textAlign: 'start' }}>
          {cert.changed ? tr('network.vpn.certChangedBody', { name: cert.name }) : tr('network.vpn.certBody', { name: cert.name })}</Text>
        <View style={{ gap: 2, paddingVertical: spacing.xs }}>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('network.vpn.certFingerprint')}</Text>
          <Text style={mono}>{fingerprint(cert.sha256)}</Text>
        </View>
        {cert.subject ? <ValueRow label={tr('network.vpn.certSubject')} value={cert.subject} /> : null}
        {cert.issuer ? <ValueRow label={tr('network.vpn.certIssuer')} value={cert.issuer} /> : null}
        {cert.gateway ? <ValueRow label={tr('network.vpn.certServer')} value={cert.gateway} /> : null}
      </Section>
      {!isAdmin && <Note>{tr('network.vpn.certNeedAdmin')}</Note>}
      <Actions>
        <Button label={tr('network.cancel')} onClick={onCancel} />
        {isAdmin && <Button primary label={tr('network.vpn.certTrust')} onClick={onTrust} />}
      </Actions>
    </View>
  );
}

// Single sign-on: the sign-in page is open in the browser; lord-netd waits for it (SSO_MINUTES).
function SsoWait({ sso, onCancel }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [, setNow] = useState(0);
  useEffect(() => { const id = setInterval(() => setNow((x) => x + 1), 1000); return () => clearInterval(id); }, []);
  const left = Math.max(0, SSO_MINUTES * 60 - Math.round((Date.now() - sso.since) / 1000));
  return (
    <View style={{ gap: spacing.m }}>
      <Section title={tr('network.vpn.ssoWaitTitle')}>
        <Text style={{ fontSize: typeScale.callout, color: t.text, lineHeight: 1.4, paddingVertical: spacing.s, textAlign: 'start' }}>
          {sso.opened ? tr('network.vpn.ssoWaitBody', { name: sso.name }) : tr('network.vpn.ssoOpenBody', { name: sso.name })}</Text>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, direction: 'ltr', textAlign: 'start', paddingBottom: spacing.s }}>{sso.url}</Text>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start', paddingBottom: spacing.s }}>
          {tr('network.vpn.ssoTimeLeft', { time: `${Math.floor(left / 60)}:${String(left % 60).padStart(2, '0')}` })}</Text>
      </Section>
      <Actions>
        {/* Cancel also disconnects the VPN: final (Hands) */}
        <Button final label={tr('network.cancel')} onClick={onCancel} />
        <Button primary={!sso.opened} final={false} label={tr('network.vpn.ssoOpen')} onClick={() => { if (openUrl(sso.url)) sso.opened = true; else sso.noBrowser = true; setNow((x) => x + 1); }} />
      </Actions>
      {sso.noBrowser && !sso.opened && <Note tone="warn">{tr('network.vpn.ssoNoBrowser')}</Note>}
    </View>
  );
}

function VpnPage({ net }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [importing, setImporting] = useState(false);
  const [editing, setEditing] = useState(null);   // net-vpn-config of the VPN being edited
  const [msg, setMsg] = useState(null);
  const [status, setStatus] = useState({});
  const [auth, setAuth] = useState(null);         // { name, user } (its password: apass)
  const apass = usePassword();                    // a secret field when it can be: lord.net.vpnCredentials sends it
  const [, setTick] = useState(0);
  const list = has() ? lord.net.vpnList() : [];
  const refresh = () => {
    const st = {};
    admin.run('net-vpn-status', '', (line) => { try { const j = JSON.parse(line); st[j.name] = j; } catch (e) { /* text */ } }, { quiet: true })
      .then(() => setStatus(st), () => {});
  };
  useEffect(() => { refresh(); const id = setInterval(refresh, 4000); return () => clearInterval(id); }, []);
  useNetEvent((text) => {
    const m = /^net vpn (\S+) (\S+)\s?(.*)$/.exec(text);
    if (!m) return;
    if (m[2] === 'connected') setMsg({ ok: true, text: tr('network.vpn.connectedMsg', { name: m[1] }) });
    else if (m[2] === 'need-auth') { apass.clear(); setAuth({ name: m[1], user: '' }); }
    else if (m[2] === 'auth-failed') setMsg({ ok: false, text: tr('network.vpn.authFailed', { name: m[1] }) });
    else if (m[2] === 'untrusted-cert' || m[2] === 'sso') setMsg(null);
    else if (m[2] === 'error' || m[2] === 'log') {
      const why = m[3] ? errorText(m[3]) : tr('network.vpn.error');
      setMsg({ ok: false, text: m[1] === '-' ? why : `${m[1]}: ${why}` });
    }
    refresh();
    setTick((x) => x + 1);
  });
  const isAdmin = admin.available();
  const up = (v) => { connectingHere.add(v.name); return run(setMsg, 'net-vpn-up', v.name).then(refresh); };
  const down = (v) => { connectingHere.delete(v.name); return run(setMsg, 'net-vpn-down', v.name).then(refresh); };
  const startEdit = (v) => {
    let cfg = null;
    admin.run('net-vpn-config', v.name, (line) => { try { cfg = JSON.parse(line); } catch (e) { /* text */ } }, { quiet: true })
      .then(() => { if (cfg) { setImporting(false); setEditing({ ...cfg, secrets: cfg.secrets || [] }); } }, (e) => setMsg({ ok: false, text: e.message }));
  };
  const field = { flex: 1 };
  const cert = vpnPrompts.cert, sso = vpnPrompts.sso;
  return (
    <Stack>
      {importing && <VpnImport onDone={() => { setImporting(false); setTick((x) => x + 1); }} />}
      {editing && <VpnImport key={editing.name} edit={editing} onDone={() => { setEditing(null); setTick((x) => x + 1); }} />}
      {cert && (
        <CertPrompt cert={cert} onCancel={() => { vpnPrompts.cert = null; setTick((x) => x + 1); }}
          onTrust={() => {
            vpnPrompts.cert = null;
            setTick((x) => x + 1);
            run(setMsg, 'net-vpn-trust', `${cert.name}\n${cert.sha256}${cert.gateway ? `\n${cert.gateway}` : ''}`, tr('network.vpn.trustedMsg', { name: cert.name })).then((r) => r != null && up({ name: cert.name }));
          }} />
      )}
      {sso && !cert && <SsoWait sso={sso} onCancel={() => { vpnPrompts.sso = null; down({ name: sso.name }); setTick((x) => x + 1); }} />}
      {auth && (
        <View style={{ gap: spacing.m }}>
          <Section title={tr('network.vpn.authTitle', { name: auth.name })}>
            <FieldRow label={tr('network.vpn.user')}>
              <TextInput spellCheck={false} value={auth.user} onChange={(user) => setAuth({ ...auth, user })} placeholder={tr('network.vpn.user')} style={field} />
            </FieldRow>
            <FieldRow label={tr('network.vpn.password')}>
              <PasswordField field={apass} placeholder={tr('network.vpn.password')} style={field} />
              <AutofillButton app="settings" service={`vpn:${auth.name}`} field={apass}
                onFill={({ username, password, filled }) => { if (!filled) apass.setText(password || ''); setAuth({ ...auth, user: username || auth.user }); }} />
            </FieldRow>
          </Section>
          <Actions>
            <Button label={tr('network.cancel')} onClick={() => { apass.clear(); setAuth(null); }} />
            <Button primary label={tr('network.vpn.saveConnect')} onClick={() => {
              const a = auth;
              setAuth(null);
              if (apass.native && apass.filled) {
                // lord-server keeps it in the keyring and sends net-vpn-credentials itself
                sent(setMsg, lord.net.vpnCredentials(a.name, a.user, apass.take()), 'net-vpn-credentials').then((r) => r != null && up({ name: a.name }));
                return;
              }
              const pw = apass.native ? '' : apass.text;
              apass.clear();
              if (pw) keyring.set('settings', { service: `vpn:${a.name}`, account: a.user, secret: pw, label: `VPN ${a.name}` }).catch(() => {});
              run(setMsg, 'net-vpn-credentials', `${a.name}\n${a.user}\n${pw}`).then((r) => r != null && up({ name: a.name }));
            }} />
          </Actions>
        </View>
      )}
      <Section title="VPN" accessory={isAdmin && !importing && !editing ? <Button small label={tr('network.vpn.add')} onClick={() => setImporting(true)} /> : null}>
        {list.length === 0 ? <SettingRow label={tr('network.vpn.none')} labelStyle={{ color: t.textDim }} /> : null}
        {list.map((v) => {
          const st = status[v.name] || {};
          const on = !!st.active;
          const busy = on || !!st.running;
          const peer = st.peers?.[0];
          const iface = net.ifs.find((i) => i.name === v.ifname);
          const who = v.sso ? ` · ${tr('network.vpn.sso')}` : v.user ? ` · ${v.user}` : '';
          const more = (v.gateways || []).length > 1 ? ` (+${v.gateways.length - 1})` : '';
          const via = on && (v.gateways || []).length > 1 && vpnGateway[v.name] ? tr('network.vpn.via', { server: vpnGateway[v.name] }) : null;
          const lines = [
            v.description ? String(v.description) : null,
            `${VPN_LABEL[v.type] || v.type} · ${v.server || ''}${more}${who}${v.clientCert ? ` · ${tr('network.vpn.clientCertShort')}` : ''}${v.fullTunnel && v.type !== 'openconnect' ? ` · ${tr('network.vpn.fullTunnel')}` : ''}${v.insecure ? ` · ⚠ ${tr('network.vpn.insecure')}` : ''}`,
            on && peer?.lastHandshake ? tr('network.vpn.handshake', { s: Math.max(0, Math.round(Date.now() / 1000 - peer.lastHandshake)), rx: formatBytes(peer.rxBytes), tx: formatBytes(peer.txBytes) }) : null,
            on && v.type !== 'wireguard' && iface ? `${iface.addresses.find((a) => a.family === 4)?.address || ''} · ${tr('network.trafficValue', { rx: formatBytes(iface.rxBytes), tx: formatBytes(iface.txBytes) })}` : null,
            v.type === 'wireguard' && v.publicKey ? tr('network.vpn.publicKey', { key: v.publicKey }) : null,
            via,
          ].filter(Boolean);
          const editable = isAdmin && FORM[v.type];
          return (
            <SettingRow key={v.name} minHeight={52} icon={<StatusDot color={on ? tint.ok : st.running ? tint.warn : tint.off} />}
              label={v.name} labelStyle={{ fontWeight: 600 }} hint={lines.join('\n')}>
              {isAdmin && v.type === 'openvpn' && v.needsAuth && <Button small label={tr('network.vpn.credentials')} onClick={() => { apass.clear(); setAuth({ name: v.name, user: '' }); }} />}
              {editable && (
                <MenuButton small title={tr('network.vpn.more')}
                  items={[{ label: tr('network.vpn.edit'), disabled: busy, onClick: () => startEdit(v) }]} />
              )}
              {isAdmin && (
                <ToolbarButton small final title={tr('network.vpn.delete')} icon={<TrashGlyph color={tint.error} />}
                  onClick={() => run(setMsg, 'net-vpn-delete', v.name).then(() => setTick((x) => x + 1))} />
              )}
              <Toggle small pending on={busy} onChange={(x) => (x ? up(v) : down(v))} />
            </SettingRow>
          );
        })}
      </Section>
      <Message msg={msg} />
    </Stack>
  );
}

// ---- Settings section ----

// ---- the rows of its menu (menus.jsx) ----

export const isWifiCard = (place) => typeof place === 'string' && place.startsWith('if:') && has() && lord.net.interfaces().some((i) => `if:${i.name}` === place && i.type === 'wifi');

// Wi-Fi with the network it is on; each other connection with its state, or its kind when it isn't a cable (a bridge that
// a program made); VPN with how many there are. Wi-Fi goes after the cables in a computer without a card for it.
export function netRows(g, tr) {
  if (!has()) return g.rows.map((r) => ({ id: r.id, icon: r.icon, label: tr(r.label) }));
  if (g.id !== 'connections') return g.rows.map((r) => { const n = lord.net.vpnList().length; return { id: r.id, icon: r.icon, label: tr(r.label), detail: n ? formatNumber(n, 0) : null }; });
  const ifs = lord.net.interfaces(), radios = ifs.filter((i) => i.type === 'wifi');
  const best = radios.find((i) => dotColor(i) === tint.ok) || radios[0];
  const wifi = g.rows.map((r) => ({ id: r.id, icon: r.icon, label: tr(r.label), detail: best ? best.ssid || null : null, dot: best ? dotColor(best) : undefined, say: best ? statusOf(best, tr) : undefined }));
  const wired = ifs.filter((i) => !isVpnIf(i) && i.type !== 'loopback' && i.type !== 'wifi').sort((a, b) => (a.type !== 'ethernet') - (b.type !== 'ethernet'))
    .map((i) => ({ id: `if:${i.name}`, icon: i.type === 'ethernet' ? 'ethernet' : 'share', label: i.name, detail: i.type !== 'ethernet' ? typeLabel(i.type, tr) : dotColor(i) === tint.ok ? null : statusOf(i, tr), dot: dotColor(i), say: statusOf(i, tr) }));
  return radios.length ? [...wifi, ...wired] : [...wired, ...wifi];
}

// row: the menu's (menumodel.js MENUS.network): "wifi", "vpn" or "if:<name>"
export function NetworkSettings({ row = 'wifi' }) {
  const { t: tr } = useLocale();
  const net = useNet();
  if (!has()) return <Stack><Note tone="warn">{tr('network.unavailable')}</Note></Stack>;
  if (row === 'vpn') return <VpnPage net={net} />;
  if (row !== 'wifi') return <InterfacePage name={row.slice(3)} net={net} />;
  // the networks, and under them the card's own addresses, traffic and configuration
  return (
    <View style={{ gap: spacing.xl }}>
      <WifiPage net={net} />
      {net.ifs.filter((i) => i.type === 'wifi').map((i) => <InterfacePage key={i.name} name={i.name} net={net} under />)}
    </View>
  );
}
