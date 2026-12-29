// firewallnotice_test.mjs — when "Your firewall rules aren't in force" is said (sdk/firewallnoticemodel.js, sdk/firewallnotice.js),
// GitHub #636. The second part bundles the real module over a small stand-in of the SDK's and a clock of its own.
//   node tests/firewallnotice_test.mjs
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const sdk = path.join(path.dirname(fileURLToPath(import.meta.url)), '../../sdk');
const { savedRules, notInForce } = await import(path.join(sdk, 'firewallnoticemodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => { n++; const g = JSON.stringify(got), w = JSON.stringify(want); if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); } };
const state = (o) => ({ mode: 'silent', trusted: [], restricted: {}, ...o });

eq('nothing saved', savedRules({ state: state(), ruleApps: [], lists: null }), false);
eq('a rule', savedRules({ state: state(), ruleApps: ['desktop:x'], lists: null }), true);
eq('"No internet"', savedRules({ state: state({ restricted: { 'desktop:x': ['internet'] } }), ruleApps: [] }), true);
eq('no flag left', savedRules({ state: state({ restricted: { 'desktop:x': [] } }), ruleApps: [] }), false);
eq('Deny what has no rule', savedRules({ state: state({ mode: 'deny' }), ruleApps: [] }), true);
eq('a blocklist on', savedRules({ state: state(), ruleApps: [], lists: { lists: [{ id: 'a', on: false }, { id: 'b', on: true }] } }), true);
eq('blocklists off', savedRules({ state: state(), ruleApps: [], lists: { lists: [{ id: 'a', on: false }] } }), false);
eq('a trusted app blocks nothing', savedRules({ state: state({ trusted: ['desktop:x'] }), ruleApps: [] }), false);
eq('turned off on purpose', savedRules({ state: state({ mode: 'off' }), ruleApps: ['desktop:x'] }), false);
eq('in force', notInForce({ daemon: true, bpf: true }), '');
eq('BPF off', notInForce({ daemon: true, bpf: false, error: 'x' }), 'bpf');
eq('the service has not said yet', notInForce({ daemon: true }), '?');
eq('no service', notInForce({ daemon: false }), 'daemon');
eq('no lord.fw', notInForce(null), '');

// ---- the module: once per session, twice in a row for "nobody answers", again when a rule changes ----
let build = null;
try { ({ build } = await import('esbuild')); } catch (e) { console.log('skipped: the module part needs esbuild (npm install)'); }
if (build) {
  const stub = {
    './i18n.js': 'export const t = (k) => k;',
    './notify.js': 'export const notify = (x) => globalThis.W.notes.push(x);',
    './windows.js': 'export const wm = { open: (...a) => globalThis.W.opened.push(a) };',
    './loginonce.js': 'export const loginFirst = (k) => { const W = globalThis.W; if (W.session.has(k)) return false; W.session.add(k); return true; };',
    './monitor.js': `const W = () => globalThis.W; const subs = [];
      export const firewallState = { get: () => ({ rev: W().rev }), subscribe: (f) => { W().bump = () => { W().rev++; f(); }; } };
      export const firewall = { available: () => true, status: () => W().status, state: () => W().state, ruleApps: () => W().rules, lists: () => null };`,
  };
  const out = await build({
    entryPoints: [path.join(sdk, 'firewallnotice.js')], bundle: true, write: false, format: 'esm',
    plugins: [{ name: 'stub', setup(b) {
      b.onResolve({ filter: /.*/ }, (a) => (stub[a.path] ? { path: a.path, namespace: 'stub' } : undefined));
      b.onLoad({ filter: /.*/, namespace: 'stub' }, (a) => ({ contents: stub[a.path] }));
    } }],
  });
  globalThis.lord = {};
  let timers = [], at = 0, seq = 1;
  globalThis.setTimeout = (f, ms) => { timers.push({ id: seq, f, at: at + ms }); return seq++; };
  globalThis.clearTimeout = (id) => { timers = timers.filter((x) => x.id !== id); };
  const run = (ms) => { const end = at + ms; for (;;) { const x = timers.filter((y) => y.at <= end).sort((a, b) => a.at - b.at)[0]; if (!x) break; timers = timers.filter((y) => y !== x); at = x.at; x.f(); } at = end; };
  let k = 0;
  const boot = async (w) => {                         // a new JavaScript context: the login, or a theme switch
    timers = [];
    globalThis.W = { notes: [], opened: [], rev: 0, rules: [], state: state(), session: new Set(), ...w };
    (await import(`data:text/javascript,${encodeURIComponent(out.outputFiles[0].text)}//${k++}`)).startFirewallNotice();
    return globalThis.W;
  };
  const off = { daemon: true, bpf: false }, on = { daemon: true, bpf: true };
  let w = await boot({ status: off, rules: ['desktop:x'] });
  run(600000);
  eq('rules and no BPF: one notification', w.notes.map((x) => [x.title, x.body]), [['firewall.notice.title', 'firewall.notice.body']]);
  w.notes[0].actions[0].run();
  eq('its button opens Settings → Privacy → Network, where the status is', w.opened, [['settings', { args: { section: 'privacy', page: 'network' } }]]);
  w.bump(); run(600000);
  eq('a rule more: not said again', w.notes.length, 1);
  w = await boot({ status: off, rules: ['desktop:x'], session: w.session });
  run(600000);
  eq('after a theme switch: not said again', w.notes.length, 0);
  w = await boot({ status: off });
  run(600000);
  eq('no rules: nothing', w.notes.length, 0);
  w.rules = ['desktop:x']; w.bump(); run(5000);
  eq('the first rule, with no BPF: said then', w.notes.length, 1);
  w = await boot({ status: on, rules: ['desktop:x'] });
  run(600000);
  eq('in force: nothing', w.notes.length, 0);
  w = await boot({ status: { daemon: false }, rules: ['desktop:x'] });
  run(13000);
  eq('nobody answers, seen once: nothing yet', w.notes.length, 0);
  w.status = on; run(600000);
  eq('the service was starting: nothing', w.notes.length, 0);
  w = await boot({ status: { daemon: true }, rules: ['desktop:x'] });
  run(13000);
  eq('connected, nothing said yet: nothing', w.notes.length, 0);
  w.status = off; run(600000);
  eq('then BPF is off: said once', w.notes.length, 1);
  w = await boot({ status: { daemon: false }, rules: ['desktop:x'] });
  run(13000); w.status = { daemon: true }; run(20000); w.status = off; run(600000);
  eq('the service comes up between two looks, with BPF off: said once', w.notes.length, 1);
  w = await boot({ status: { daemon: true }, rules: ['desktop:x'] });
  run(6000000);
  eq('it never says anything: nothing, and it stops looking', [w.notes.length, timers.length], [0, 0]);
  w = await boot({ status: { daemon: false }, rules: ['desktop:x'] });
  run(600000);
  eq('nobody answers, seen twice: said once', w.notes.length, 1);
}
console.log(`firewallnotice_test: ${n - bad}/${n} ok`);
process.exit(bad ? 1 : 0);
