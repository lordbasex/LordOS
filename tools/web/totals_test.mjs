// totals_test.mjs — the saved visit totals and the short retention of the request logs (totals.mjs, GitHub #639), against
// a pretended AWS: an `aws` program that counts invented requests and writes down every call. Nothing real is reached.
//   node tools/web/totals_test.mjs
import assert from 'node:assert';
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { RETENTION_DAYS, RETENTION_VALUES } from './statsqueries.mjs';
import { checkTotals, periodsBetween, planSave, emptyTotals, duePeriods } from './totals.mjs';

const here = path.dirname(fileURLToPath(import.meta.url)), repo = path.join(here, '../..');
const T = fs.mkdtempSync(path.join(os.tmpdir(), 'lordos-totals-'));
let n = 0;
const ok = (name, fn) => { fn(); n++; console.log(`ok ${name}`); };

// the pretended AWS: 3 people a day (one of them the same every day) and 2 computers, from 2026-11-11 at noon
fs.mkdirSync(path.join(T, 'bin'));
fs.writeFileSync(path.join(T, 'bin/aws'), `#!${process.execPath}
const fs = require('fs'), a = process.argv.slice(2), S = ${JSON.stringify(path.join(T, 'state.json'))};
fs.appendFileSync(${JSON.stringify(path.join(T, 'calls'))}, a[4] + ' ' + a[5] + '\\n');
const st = JSON.parse(fs.readFileSync(S)), arg = (k) => a[a.indexOf(k) + 1];
const D = 86400, out = (x) => console.log(JSON.stringify(x));
if (a[5] === 'describe-log-groups') out({ logGroups: [{ logGroupName: 'g', creationTime: Date.UTC(2026, 10, 11, 12), retentionInDays: st.retention }] });
else if (a[5] === 'put-retention-policy') { st.retention = +arg('--retention-in-days'); fs.writeFileSync(S, JSON.stringify(st)); }
else if (a[5] === 'start-query') { fs.writeFileSync(S, JSON.stringify({ ...st, q: arg('--query-string'), s: +arg('--start-time'), e: +arg('--end-time') })); out({ queryId: 'x' }); }
else if (a[5] === 'get-query-results') {
  const upd = /InRelease|\\.deb/.test(st.q), ev = [];
  for (let d = Date.UTC(2026, 10, 11) / 1000; d <= st.e; d += D) for (const [i, ip] of (upd ? ['192.0.2.1', '192.0.2.' + (2 + d / D % 200)] : ['192.0.2.1', '198.51.100.' + d / D % 250, '203.0.113.' + d / D % 250]).entries()) {
    const t = d + 13 * 3600; if (t < st.s || t > st.e || (upd && d < Date.UTC(2026, 10, 12) / 1000)) continue;
    ev.push({ ip, k: /c-country\` as k/.test(st.q) ? ['AR', 'BR', '-'][i] : /sistema as k/.test(st.q) ? ['Linux', 'Windows', 'iOS'][i] : /arq\\) as k/.test(st.q) ? '0.8.10.4/amd64' : undefined });
    if (st.extra && d === st.extra && !upd) ev.push({ ip, k: ev.at(-1).k });
  }
  const g = new Map(); if (!/ as k/.test(st.q)) g.set(undefined, []);
  for (const x of ev) g.set(x.k, [...(g.get(x.k) || []), x.ip]);
  out({ status: 'Complete', results: [...g].map(([k, v]) => [{ field: 'n', value: String(v.length) }, { field: 'u', value: String(new Set(v).size) }, ...(k === undefined ? [] : [{ field: 'k', value: k }])]) });
} else { console.error('not pretended: ' + a.join(' ')); process.exit(1); }
`, { mode: 0o755 });
const state = (x) => fs.writeFileSync(path.join(T, 'state.json'), JSON.stringify(x));
const F = path.join(T, 'totals.json'), CALLS = path.join(T, 'calls');
const calls = () => (fs.existsSync(CALLS) ? fs.readFileSync(CALLS, 'utf8') : '');
function run(cmd, now, ...more) {
  fs.rmSync(CALLS, { force: true });
  const r = spawnSync(process.execPath, [path.join(here, 'totals.mjs'), cmd, '--file', F, ...more], { encoding: 'utf8',
    env: { PATH: `${T}/bin:/usr/bin:/bin`, HOME: T, LORDOS_DEPLOY_ENV: '/nonexistent', LORDOS_AWS_PROFILE: 'p', LORDOS_STATS_LOG_GROUP: 'g', LORDOS_TOTALS_NOW: now } });
  return { code: r.status, out: r.stdout + r.stderr };
}
const NOW = '2026-12-25T18:00:00Z';

ok('a retention CloudWatch takes', () => assert(RETENTION_VALUES.includes(RETENTION_DAYS)));
ok('a dry run counts, writes and changes nothing', () => {
  state({ retention: 400 });
  const r = run('save', NOW);
  assert.equal(r.code, 0, r.out); assert.match(r.out, /Dry run/); assert(!fs.existsSync(F));
  assert.equal(calls(), 'logs describe-log-groups\n');
});
ok('nothing is shortened before the totals are saved', () => {
  const r = run('shorten', NOW, '--apply');
  assert.equal(r.code, 1); assert.doesNotMatch(calls(), /put-retention/);
});
ok('save --apply: every day, week and month that ended', () => {
  const r = run('save', NOW, '--apply');
  assert.equal(r.code, 0, r.out);
  const t = JSON.parse(fs.readFileSync(F));
  assert.equal(Object.keys(t.days).length, 42);                    // 11 November to 22 December
  assert.deepEqual(t.days['2026-11-12'].site, { views: 3, visitors: 3 });
  assert.deepEqual(t.days['2026-11-11'].updates, { checks: 0, computers: 0 });   // not counted before the policy said so
  assert.deepEqual(t.weeks['2026-11-16'].site, { views: 21, visitors: 15 });
  assert.deepEqual(t.months['2026-11'].site, { views: 60, visitors: 41 });
  assert.deepEqual(t.months['2026-11'].versions['0.8.10.4/amd64'], { downloads: 38, computers: 20 });
  assert.doesNotMatch(fs.readFileSync(F, 'utf8'), /192\.0\.2|198\.51|203\.0/);
  assert.equal(fs.statSync(F).mode & 0o777, 0o600);
  assert.equal(run('check', NOW).code, 0);
  const again = run('save', NOW, '--apply');
  assert.equal(again.code, 0); assert.doesNotMatch(calls(), /start-query/);
});
const good = () => JSON.parse(fs.readFileSync(F));
ok('the checks catch a wrong, missing or foreign value', () => {
  const now = Date.parse(NOW), broken = (f) => { const t = good(); f(t); return checkTotals(t, now).join('; '); };
  assert.equal(broken(() => {}), '');
  assert.match(broken((t) => { delete t.days['2026-11-20']; }), /day 2026-11-20 is missing/);
  assert.match(broken((t) => { delete t.months['2026-11']; }), /month 2026-11 is missing/);
  assert.match(broken((t) => { t.weeks['2026-11-16'].site.views++; }), /add up to 21/);
  assert.match(broken((t) => { t.weeks['2026-11-16'].site.visitors = 1; }), /outside/);
  assert.match(broken((t) => { t.days['2026-11-20'].countries['192.0.2.1'] = { views: 1, visitors: 1 }; }), /192\.0\.2\.1/);
  assert.match(broken((t) => { t.days['2026-11-20'].ip = '192.0.2.1'; }), /unknown ip/);
  assert.match(broken((t) => { t.weeks['2026-11-17'] = t.weeks['2026-11-16']; }), /isn't the start of a week/);
});
// a month later: by then 14 November is among the days that shortening deletes
const LATER = '2027-01-25T18:00:00Z';
ok('save --apply again adds what ended since', () => {
  const r = run('save', LATER, '--apply');
  assert.equal(r.code, 0, r.out);
  assert.deepEqual(good().months['2026-12'].site, { views: 93, visitors: 63 });   // a month's distinct visitors
});
ok('shorten: a dry run changes nothing', () => {
  const r = run('shorten', LATER);
  assert.equal(r.code, 0, r.out); assert.match(r.out, /Dry run/); assert.doesNotMatch(calls(), /put-retention/);
});
ok('shorten refuses when the logs and the file disagree', () => {
  state({ retention: 400, extra: Date.UTC(2026, 10, 14) / 1000 });
  const r = run('shorten', LATER, '--apply');
  assert.equal(r.code, 1); assert.match(r.out, /day 2026-11-14.*not changed/); assert.doesNotMatch(calls(), /put-retention/);
});
ok('shorten refuses with a day missing', () => {
  const keep = fs.readFileSync(F); const t = good(); delete t.days['2026-12-01']; fs.writeFileSync(F, JSON.stringify(t));
  state({ retention: 400 });
  const r = run('shorten', LATER, '--apply');
  assert.equal(r.code, 1); assert.equal(calls(), ''); fs.writeFileSync(F, keep);
});
ok('shorten --apply, once', () => {
  let r = run('shorten', LATER, '--apply');
  assert.equal(r.code, 0, r.out); assert.equal(JSON.parse(fs.readFileSync(path.join(T, 'state.json'))).retention, RETENTION_DAYS);
  r = run('shorten', LATER, '--apply');
  assert.equal(r.code, 0); assert.match(r.out, /nothing to do/);
});
ok('a day lost before it was saved is written down, not hidden', () => {
  const late = '2027-04-20T00:00:00Z', r = run('save', late, '--apply');     // four months without saving
  assert.equal(r.code, 0, r.out); assert(good().lost.includes('day 2027-01-24')); assert(good().lost.includes('month 2027-01'));
  assert.match(run('check', late).out, /lost/);
});
ok('under 60 days a month has no distinct visitors', () => {
  const t = emptyTotals('2027-01-01'), D = 86400000, now = Date.parse('2027-02-03T01:00:00Z');
  const month = (keep) => planSave(t, Math.ceil((now - keep * D) / D) * D, now).todo.find((x) => x.kind === 'month').how;
  assert.equal(month(30), 'days'); assert.equal(month(60), 'logs');
});
ok('weeks start on Monday, months on the 1st, UTC', () => {
  assert.equal(periodsBetween('week', Date.parse('2026-11-11T12:00:00Z'), Date.parse('2026-11-17'))[0].key, '2026-11-09');
  assert.deepEqual(duePeriods('month', '2026-11-11', Date.parse('2027-01-03')).map((x) => x.key), ['2026-11', '2026-12']);
});
ok('the file never goes into the repository', () => {
  const r = spawnSync(process.execPath, [path.join(here, 'totals.mjs'), 'check', '--file', path.join(repo, 'x.json')], { encoding: 'utf8' });
  assert.equal(r.status, 1); assert.match(r.stderr, /outside the repository/);
});
ok('stats.mjs setup never shortens a group that exists', () => {
  const s = fs.readFileSync(path.join(here, 'stats.mjs'), 'utf8');
  assert.match(s, /if \(!kept\) aws\(\['logs', 'put-retention-policy'/);
});
ok('the legal pages say the same number of days, and no other', () => {
  const days = { en: 'days', es: 'días', pt: 'dias' };
  for (const l of ['en', 'es', 'pt']) {
    const c = fs.readFileSync(path.join(repo, `web/content/legal/cookies-and-statistics.${l}.md`), 'utf8');
    const p = fs.readFileSync(path.join(repo, `web/content/legal/privacy.${l}.md`), 'utf8');
    for (const [name, s, least] of [['cookies', c, 2], ['privacy', p, 3]]) {
      assert.doesNotMatch(s, /13 (months|meses)|400/, `${name}.${l}`);
      const said = [...s.matchAll(new RegExp(`(\\d+) ${days[l]}`, 'g'))].map((m) => +m[1]);
      assert(said.filter((x) => x === RETENTION_DAYS).length >= least, `${name}.${l}: ${said}`);
    }
    // what is published (visitors per country, on /language/) is said, and nothing says that nothing is
    if (fs.existsSync(path.join(repo, 'web/content/visits-by-country.json'))) for (const s of [c, p]) {
      assert.match(s, /\]\(\/language\/\)/, l);
      assert.doesNotMatch(s, /don't publish these statistics|No publicamos estas estadísticas|Não publicamos essas estatísticas/, l);
    }
    // the sentence about a month's distinct visitors goes when the logs last long enough to count them
    assert.equal(new RegExp({ en: 'per day and per week only', es: 'solo por día y por semana', pt: 'só por dia e por semana' }[l]).test(c), RETENTION_DAYS < 60, `cookies.${l}`);
  }
});
fs.rmSync(T, { recursive: true });
console.log(`totals_test: ${n} passed`);
