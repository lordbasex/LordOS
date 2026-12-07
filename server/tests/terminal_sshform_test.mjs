// The ssh form over a profile's command (apps/terminal/sshform.js): reading a command into fields, writing the fields
// back, and that nothing a field holds can become another command.
import assert from 'node:assert/strict';
import { shellWord, shellWords, parseSsh, buildSsh, formOf, formErrors, applyForm, commandToForm, emptyForm } from '../../apps/terminal/sshform.js';

let n = 0;
const ok = (c, m) => { n++; assert.ok(c, m); };
const eq = (a, b, m) => { n++; assert.deepEqual(a, b, m); };

// ---- words ----
eq(shellWords('a  b\tc').words.map((w) => w.v), ['a', 'b', 'c'], 'spaces and tabs');
eq(shellWords(`a 'b c' "d e" f\\ g`).words.map((w) => w.v), ['a', 'b c', 'd e', 'f g'], 'quotes and a backslash');
eq(shellWords(`"a\\"b" 'it'\\''s'`).words.map((w) => w.v), ['a"b', "it's"], 'escapes inside quotes');
eq(shellWords('~/x "~/y" ~').words.map((w) => w.tilde), [true, false, true], 'a tilde the shell expands, and one it does not');
for (const bad of ['a; b', 'a | b', 'a && b', 'a > f', 'a < f', '$(x)', '`x`', 'a $HOME', '"a $HOME"', '"a `x`"', 'a*', 'a?', '{a,b}', 'a #c', '!x', '(a)'])
  eq(shellWords(bad).reason, 'shell', `refused: ${bad}`);
eq(shellWords("a 'b").reason, 'quote', 'an open quote');
eq(shellWords('a "b').reason, 'quote', 'an open double quote');
eq(shellWords('a\\').reason, 'quote', 'a backslash at the end');
eq(shellWords('~other/x').reason, 'shell', "another person's home");
eq(shellWord('abc'), 'abc');
eq(shellWord('a b'), "'a b'");
eq(shellWord("it's"), "'it'\\''s'");
eq(shellWord(''), "''");
eq(shellWord('~/.ssh/id_ed25519', { tilde: true }), '~/.ssh/id_ed25519', 'a home path stays expandable');
eq(shellWord('~/my keys/id', { tilde: true }), "~/'my keys/id'", 'and its odd rest is quoted');
eq(shellWord('~/x'), "'~/x'", 'a tilde that is not a path is quoted');
eq(shellWord('a;rm -rf /'), "'a;rm -rf /'");
eq(shellWord('$(reboot)'), "'$(reboot)'");
// every written word reads back as itself
for (const v of ['a b', "it's", 'x;y', '$(x)', '`x`', 'a|b', 'a&b', 'a>b', '*', '~', 'tab\there', '"q"', '\\', '', '[::1]', 'ñandú', '-x'])
  eq(shellWords(`ssh ${shellWord(v)}`).words[1].v, v, `round trip of ${JSON.stringify(v)}`);

// ---- reading ----
const full = 'ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ServerAliveInterval=60 -o ServerAliveCountMax=3 root@192.0.2.66 -i ~/.ssh/id_ed25519';
let r = parseSsh(full);
ok(r.ok, 'the usual command reads');
eq(formOf(r.parts), { protocol: 'ssh', user: 'root', host: '192.0.2.66', port: '', auth: 'key', keyFile: '~/.ssh/id_ed25519',
  strict: { on: true, value: 'no' }, knownHosts: { on: true, value: '/dev/null' }, aliveInterval: { on: true, value: '60' },
  aliveCount: { on: true, value: '3' }, other: '' }, 'its fields');
eq(buildSsh(r.parts), full, 'and writes back the same');

const shapes = [
  ['ssh example.com', { host: 'example.com', user: '' }],
  ['ssh ana@example.com', { host: 'example.com', user: 'ana' }],
  ['ssh -p 2222 ana@example.com', { port: '2222' }],
  ['ssh -p2222 ana@example.com', { port: '2222' }],
  ['ssh ana@example.com -p 2222', { port: '2222' }],
  ['ssh -l ana example.com', { user: 'ana', host: 'example.com' }],
  ['ssh -i ~/.ssh/id_ed25519 example.com', { auth: 'key', keyFile: '~/.ssh/id_ed25519' }],
  ['ssh -i/home/ana/key example.com', { auth: 'key', keyFile: '/home/ana/key' }],
  ["ssh -i '/home/ana/my keys/id' example.com", { keyFile: '/home/ana/my keys/id' }],
  ['ssh -oStrictHostKeyChecking=accept-new example.com', { strict: { on: true, value: 'accept-new' } }],
  ['ssh -o "ServerAliveInterval 30" example.com', { aliveInterval: { on: true, value: '30' } }],
  ['ssh -o serveralivecountmax=5 example.com', { aliveCount: { on: true, value: '5' } }],
  ['ssh -o UserKnownHostsFile=~/.ssh/known_test example.com', { knownHosts: { on: true, value: '~/.ssh/known_test' } }],
  ['ssh -A -v example.com', { other: '-A -v' }],
  ['ssh -Av -J jump.example.com -o Compression=yes ana@example.com', { other: '-Av -J jump.example.com -o Compression=yes' }],
  ['ssh -L 8080:localhost:80 ana@example.com', { other: '-L 8080:localhost:80' }],
  ['ssh -vp 22 example.com', { other: '-vp 22', port: '' }],
  ['ssh ana@[2001:db8::1]', { host: '[2001:db8::1]' }],
  ['ssh ana@2001:db8::1', { host: '2001:db8::1' }],
  ['ssh corp\\\\ana@example.com', { user: 'corp\\ana' }],
  ['ssh ana@corp@example.com', { user: 'ana@corp', host: 'example.com' }],
  ['  ssh   -p  22    example.com  ', { port: '22' }],
];
for (const [cmd, want] of shapes) {
  const c = commandToForm(cmd);
  ok(c.ok, `reads: ${cmd} (${c.reason || ''})`);
  for (const [k, v] of Object.entries(want)) eq(c.form[k], v, `${cmd}: ${k}`);
  // command → form → command: unchanged but for its spaces
  const a = applyForm(c.parts, c.form);
  ok(a.ok, `writes: ${cmd}`);
  eq(a.text, cmd.trim().replace(/\s+/g, ' ').replace("'/home/ana/my keys/id'", "'/home/ana/my keys/id'"), `unchanged: ${cmd}`);
}
// the spaces inside quotes are not "spaces between words"
{
  const cmd = "ssh -i '/home/ana/my  keys/id' example.com";
  const c = commandToForm(cmd);
  eq(applyForm(c.parts, c.form).text, cmd, 'two spaces inside a quoted path stay');
}

const refused = [
  ['', 'empty'], ['   ', 'empty'],
  ['ssh example.com\nls', 'lines'], ['cd /tmp\nssh example.com', 'lines'], ['ssh example.com\\nls', 'lines'],
  ['mosh example.com', 'notSsh'], ['sudo ssh example.com', 'notSsh'], ['/usr/bin/ssh example.com', 'notSsh'], ["'ssh' example.com", 'notSsh'],
  ['ssh example.com ls -la', 'remote'], ['ssh example.com uptime', 'remote'],
  ['ssh example.com | tee log', 'shell'], ['ssh example.com; reboot', 'shell'], ['ssh $HOST', 'shell'], ['ssh example.com && ls', 'shell'],
  ['ssh `cat host`', 'shell'], ['ssh "$(cat host)"', 'shell'], ['ssh example.com > out', 'shell'],
  ['ssh -p 22 -p 23 example.com', 'twice'], ['ssh -i a -i b example.com', 'twice'], ['ssh -l ana bea@example.com', 'twice'],
  ['ssh -o StrictHostKeyChecking=no -o stricthostkeychecking=yes example.com', 'twice'],
  ['ssh', 'noHost'], ['ssh -p 22', 'noHost'], ['ssh -v', 'noHost'],
  ['ssh -p', 'shape'], ['ssh -Z example.com', 'shape'], ['ssh -- example.com', 'shape'], ['ssh ssh://ana@example.com:22', 'shape'],
  ['ssh @example.com', 'shape'], ['ssh ana@', 'shape'], ['ssh -p ssh example.com', 'shape'],
  ['ssh -o StrictHostKeyChecking=maybe example.com', 'shape'], ['ssh -o ServerAliveInterval=soon example.com', 'shape'],
  ["ssh 'exa mple.com'", 'shape'], ['ssh "example.com;reboot"', 'shape'],
  [`ssh ${'x'.repeat(5000)}`, 'long'],
  ["ssh 'example.com", 'quote'],
];
for (const [cmd, reason] of refused) {
  const c = commandToForm(cmd);
  if (reason === 'empty') { ok(c.ok && c.form.host === '', `an empty text is an empty form: ${JSON.stringify(cmd)}`); continue; }
  ok(!c.ok, `stays a command: ${cmd.slice(0, 60)}`);
  eq(c.reason, reason, `why: ${cmd.slice(0, 60)}`);
}

// ---- writing ----
const mk = (patch) => ({ ...emptyForm(), ...patch });
let a = applyForm([], mk({ host: 'example.com' }));
eq(a.text, 'ssh example.com', 'the smallest form');
a = applyForm([], mk({ user: 'ana', host: 'example.com', port: '2222', auth: 'key', keyFile: '~/.ssh/id_ed25519',
  strict: { on: true, value: 'no' }, knownHosts: { on: true, value: '/dev/null' }, aliveInterval: { on: true, value: '60' },
  aliveCount: { on: true, value: '3' }, other: '-A -o Compression=yes' }));
eq(a.text, 'ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ServerAliveInterval=60 -o ServerAliveCountMax=3 -p 2222 -i ~/.ssh/id_ed25519 -A -o Compression=yes ana@example.com',
  'a new form in its usual order');
eq(formOf(a.parts), formOf(parseSsh(a.text).parts), 'the parts it returns are the command read again');
// a changed field changes only its own words
r = commandToForm(full);
a = applyForm(r.parts, { ...r.form, port: '2200' });
eq(a.text, full.replace(' root@', ' -p 2200 root@'), 'a port added goes before where to connect, after the options');
a = applyForm(r.parts, { ...r.form, aliveInterval: { on: true, value: '30' } });
eq(a.text, full.replace('ServerAliveInterval=60', 'ServerAliveInterval=30'), 'one option changed in place');
a = applyForm(r.parts, { ...r.form, strict: { on: false, value: 'no' } });
eq(a.text, full.replace('-o StrictHostKeyChecking=no ', ''), 'an option unticked leaves');
a = applyForm(r.parts, { ...r.form, auth: 'ask' });
eq(a.text, full.replace(' -i ~/.ssh/id_ed25519', ''), 'asking for the password drops the key');
a = applyForm(r.parts, { ...r.form, user: 'admin' });
eq(a.text, full.replace('root@', 'admin@'), 'the user changed');
a = applyForm(r.parts, { ...r.form, user: '' });
eq(a.text, full.replace('root@', ''), 'no user');
a = applyForm(r.parts, { ...r.form, other: '-v' });
eq(a.text, full.replace(' root@', ' -v root@'), 'another option goes before where to connect');
a = applyForm(r.parts, { ...r.form, keyFile: '~/keys dir/id' });
eq(a.text, full.replace('~/.ssh/id_ed25519', "~/'keys dir/id'"), 'a key path with a space is one word, still under the home folder');
// -l stays -l
r = commandToForm('ssh -l ana example.com');
eq(applyForm(r.parts, { ...r.form, user: 'bea' }).text, 'ssh -l bea example.com');
eq(applyForm(r.parts, { ...r.form, user: '' }).text, 'ssh example.com');
// the option's own spelling is kept when its value changes
r = commandToForm('ssh -o serveralivecountmax=5 example.com');
eq(applyForm(r.parts, { ...r.form, aliveCount: { on: true, value: '7' } }).text, 'ssh -o serveralivecountmax=7 example.com');

// ---- nothing a field holds becomes another command ----
const evil = ['x; reboot', 'x | sh', 'x && reboot', '$(reboot)', '`reboot`', 'x\nreboot', 'x\rreboot', "x' ; reboot ; '", 'x > /etc/passwd', '-oProxyCommand=reboot', 'x y', 'x\tz', 'x\x00y'];
for (const e of evil) {
  ok(formErrors(mk({ host: e })).length > 0, `a host is refused: ${JSON.stringify(e)}`);
  ok(formErrors(mk({ host: 'example.com', user: e })).length > 0, `a user is refused: ${JSON.stringify(e)}`);
  ok(formErrors(mk({ host: 'example.com', port: e })).includes('port'), `a port is refused: ${JSON.stringify(e)}`);
  ok(formErrors(mk({ host: 'example.com', aliveInterval: { on: true, value: e } })).includes('aliveInterval'), `seconds are refused: ${JSON.stringify(e)}`);
  ok(formErrors(mk({ host: 'example.com', aliveCount: { on: true, value: e } })).includes('aliveCount'), `a count is refused: ${JSON.stringify(e)}`);
  ok(formErrors(mk({ host: 'example.com', strict: { on: true, value: e } })).includes('strict'), `a strict value is refused: ${JSON.stringify(e)}`);
  ok(!applyForm([], mk({ host: e })).ok, 'and no command is written');
  // a key file and a known-hosts file are paths: any printable text, written as one word
  if (!/[\x00-\x1f]/.test(e) && e[0] !== '-') {
    const w = applyForm([], mk({ host: 'example.com', auth: 'key', keyFile: e, knownHosts: { on: true, value: e } }));
    ok(w.ok, `a path with odd characters is written: ${JSON.stringify(e)}`);
    const back = shellWords(w.text);
    ok(back.ok, 'what was written is plain words to a shell');
    const f = formOf(parseSsh(w.text).parts);
    eq([f.keyFile, f.knownHosts.value, f.host], [e, e, 'example.com'], 'and reads back as the same paths');
  } else {
    ok(formErrors(mk({ host: 'example.com', auth: 'key', keyFile: e })).length > 0, `a key path is refused: ${JSON.stringify(e)}`);
  }
}
ok(formErrors(mk({ host: 'example.com', auth: 'key', keyFile: '' })).includes('keyFile'), 'a key file is needed');
ok(formErrors(mk({ host: '' })).includes('host'), 'a host is needed');
ok(formErrors(mk({ host: 'example.com', port: '0' })).includes('port') && formErrors(mk({ host: 'example.com', port: '65536' })).includes('port'), 'ports 1 to 65535');
eq(formErrors(mk({ host: 'example.com', port: '65535' })), [], 'the last port');
// the other options: only options, nothing the form shows, nothing a shell would run
for (const bad of ['; reboot', '| sh', '$(x)', '-p 22', '-i key', '-l ana', '-o StrictHostKeyChecking=no', 'other.example.com', 'ls -la', "'-v", '-Z', '--'])
  ok(formErrors(mk({ host: 'example.com', other: bad })).includes('other'), `other options refused: ${bad}`);
for (const good of ['-v', '-A -C', '-J jump.example.com', '-o Compression=yes', "-o 'ProxyJump ana@jump.example.com'", '-L 8080:localhost:80 -N'])
  eq(formErrors(mk({ host: 'example.com', other: good })), [], `other options taken: ${good}`);

console.log(`terminal-sshform-test: ${n} checks passed`);
