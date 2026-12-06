// vpn_secret_lines_test.mjs — a VPN's secrets typed into secret fields (docs/TEXT-INPUT-SECRET.md): the configuration
// sent to lord-netd must be, byte for byte, what apps/settings/vpnform.js configLines builds with the text in the form.
// tests/vpn_secret_fixture.json holds, for each case, the fields, the form without its secrets, the secrets as typed,
// the lines with a place for each ("<key>=") and the configuration expected. Here: the place lines are what
// configLines gives with secretKeys, and the expected text is what configLines gives with the text. build/secuse-test
// reads the same file and checks that lord-server's builder (secuse_vpn_config) turns lines + secrets into expected.
// `node tests/vpn_secret_lines_test.mjs --write` writes the fixture again from the cases below.
import { readFileSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { configLines } from '../../apps/settings/vpnform.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const file = path.join(here, 'vpn_secret_fixture.json');
const F = (k, secret, kind) => [k, null, null, null, !!secret, false, kind];
const PEM = '-----BEGIN CERTIFICATE-----\nAAAA\nBBBB\n-----END CERTIFICATE-----', KEY = '-----BEGIN PRIVATE KEY-----\nCCCC\n-----END PRIVATE KEY-----';
const CASES = [
  { name: 'pptp: one password', fields: [F('server'), F('user'), F('password', true), F('routes')], form: { server: 'vpn.example.org', user: 'ana', routes: '10.0.0.0/8' }, secrets: { password: 'clave 1' } },
  { name: 'spaces around a secret are trimmed, as around a value', fields: [F('server'), F('user'), F('password', true)], form: { server: ' vpn.example.org ', user: 'ana' }, secrets: { password: '  cl ave  ' } },
  { name: 'a secret of only spaces is not sent', fields: [F('server'), F('user'), F('password', true), F('routes')], form: { server: 's', user: 'u', routes: 'r' }, secrets: { password: '   ' } },
  { name: 'ipsec with a shared key: =, quotes, a backslash and non-ASCII are kept', fields: [F('server'), F('auth'), F('psk', true), F('remote_id')], form: { server: 's.example', auth: 'psk', remote_id: 'id' }, secrets: { psk: 'a=b"c\\d ñ€😀' } },
  { name: 'fortinet: two secrets and a client certificate between them', fields: [F('host'), F('port'), F('alt-hosts', false, 'gateways'), F('auth'), F('user'), F('password', true), F('client-cert', false, 'certfiles'), F('key-password', true), F('description')],
    form: { host: 'fw.example', port: '443', gateways: ['a.example', ' b.example '], auth: 'password', user: 'ana', cert: PEM, key: KEY, description: 'Oficina' }, secrets: { password: 'p4ss', 'key-password': 'k3y pass' } },
  { name: 'the secret is the last line', fields: [F('server'), F('password', true)], form: { server: 's' }, secrets: { password: 'x' } },
  { name: 'the secret is the only line', fields: [F('password', true)], form: {}, secrets: { password: 'solo' } },
  { name: 'an edit that forgets certificates', fields: [F('host'), F('password', true)], form: { host: 'h', forgetCerts: true }, secrets: { password: 'nueva' }, edit: true },
  { name: 'no secret typed (kept as it was): nothing for lord-server to add', fields: [F('server'), F('user'), F('password', true)], form: { server: 's', user: 'u' }, secrets: {} },
  { name: 'a non-breaking space around it is trimmed too', fields: [F('server'), F('password', true)], form: { server: 's' }, secrets: { password: '  clave ' } },
];
const built = CASES.map((c) => {
  const edit = c.edit ? { secrets: [] } : null;
  const given = Object.keys(c.secrets);
  return { name: c.name, lines: configLines(c.fields, c.form, edit, given), secrets: c.secrets, expected: configLines(c.fields, { ...c.form, ...c.secrets }, edit) };
});
if (process.argv.includes('--write')) { writeFileSync(file, `${JSON.stringify(built, null, 1)}\n`); console.log(`wrote ${built.length} cases`); process.exit(0); }

let ok = 0, bad = 0;
const eq = (name, a, b) => { if (JSON.stringify(a) === JSON.stringify(b)) ok++; else { bad++; console.error(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); } };
const kept = JSON.parse(readFileSync(file, 'utf8'));
eq('the fixture has every case', kept.map((c) => c.name), built.map((c) => c.name));
for (const [i, c] of built.entries()) {
  eq(`${c.name}: the lines with a place for each secret`, kept[i]?.lines, c.lines);
  eq(`${c.name}: the configuration with the text`, kept[i]?.expected, c.expected);
  eq(`${c.name}: the secrets`, kept[i]?.secrets, c.secrets);
  // a secret's place is a line that is exactly "<key>=": nothing else in the lines looks like one
  const places = c.lines.split('\n').filter((l) => /^(password|psk|key-password)=$/.test(l)).map((l) => l.slice(0, -1));
  eq(`${c.name}: one place per secret, and no other`, places, Object.keys(c.secrets));
  // no secret's text is in the lines JavaScript sends
  for (const v of Object.values(c.secrets)) if (v.trim()) eq(`${c.name}: the lines hold no secret`, c.lines.includes(v.trim()), false);
}
console.log(bad ? `vpn-secret-lines-test: ${bad} FAILED` : `vpn-secret-lines-test: ${ok} ok`);
if (bad) process.exit(1);
