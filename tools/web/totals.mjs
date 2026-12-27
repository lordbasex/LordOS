#!/usr/bin/env node
// Saves lordos.org's visit and update totals per day, week and month, without any IP address, and only then shortens how
// long the request logs they come from are kept (GitHub #639). The logs hold every visitor's IP address; the totals are
// plain numbers.
//
//   node tools/web/totals.mjs save    --file <totals.json> [--apply]   counts what the file still lacks and adds it
//   node tools/web/totals.mjs check   --file <totals.json>             checks the file; no AWS
//   node tools/web/totals.mjs shorten --file <totals.json> [--apply]   checks the file, compares it with the logs and sets
//                                                                      the retention to RETENTION_DAYS (statsqueries.mjs)
//
// Without --apply nothing is written, here or on AWS: `save` and `shorten` only say what they would do. `shorten --apply`
// deletes logs for good (CloudWatch has no undo), so it refuses while a day, week or month is missing from the file, a
// check fails or the file and the logs disagree. Once the retention is short, run `save --apply` at least once a week: a
// day that leaves the logs before it is saved is lost.
//
// What is kept: page views and distinct visitors, and LordOS computers that check for updates (since 2026-11-12, as the
// privacy policy says), each in total and per country; visitors per system; downloads and computers per LordOS version.
// Distinct counts can't be added up: a week's or a month's visitors are counted from its own logs. While the retention is
// shorter than a month plus CloudFront's delay, a month's distinct counts can't be made: they are saved as null, and its
// page views come from its days. There is no year's count of distinct visitors at all.
//
// The file is private: it goes outside the repository. Days, weeks (Monday to Sunday) and months are UTC. Settings: the
// environment or ~/.aws/.lordos-deploy-env, as in stats.mjs, read only by `save` and `shorten`.
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { RETENTION_DAYS, RETENTION_VALUES, HUMAN_PAGES, OS, CHECK, DEB } from './statsqueries.mjs';

const DAY = 86400000;
const REPO_ROOT = path.dirname(path.dirname(path.dirname(fileURLToPath(import.meta.url))));
export const UPDATES_SINCE = '2026-11-12';
const SETTLE = 2 * DAY;            // a period is counted two days after it ended: CloudFront delivers some logs late
const ROW_LIMIT = 10000;           // Logs Insights' most rows per query

// ---- periods (UTC) ----

export const dayOf = (ms) => new Date(ms).toISOString().slice(0, 10);
const at = (day) => Date.parse(`${day}T00:00:00Z`);
const mondayOf = (ms) => { const d = Math.floor(ms / DAY) * DAY; return d - ((new Date(d).getUTCDay() + 6) % 7) * DAY; };
// 'day' and 'week' are keyed by their first day, 'month' by YYYY-MM
export function periodsBetween(kind, from, to) {
  const out = [];
  if (kind === 'month') {
    for (let d = new Date(`${dayOf(from).slice(0, 7)}-01T00:00:00Z`); +d < to;) {
      const n = new Date(Date.UTC(d.getUTCFullYear(), d.getUTCMonth() + 1, 1));
      out.push({ key: dayOf(+d).slice(0, 7), start: +d, end: +n });
      d = n;
    }
    return out;
  }
  const step = kind === 'week' ? 7 * DAY : DAY;
  for (let d = kind === 'week' ? mondayOf(from) : Math.floor(from / DAY) * DAY; d < to; d += step) out.push({ key: dayOf(d), start: d, end: d + step });
  return out;
}
const KINDS = [['days', 'day'], ['weeks', 'week'], ['months', 'month']];

// Every period that has ended and settled by now, from the first day there are logs of
export function duePeriods(kind, first, now) {
  return periodsBetween(kind, at(first), now).filter((p) => p.end + SETTLE <= now);
}

// ---- the file ----

export const emptyTotals = (first) => ({ version: 1, timezone: 'UTC', first, days: {}, weeks: {}, months: {}, lost: [] });

const COUNTRY = /^([A-Z]{2}|-)$/, SYSTEM = /^(Android|iOS|ChromeOS|Windows|macOS|Linux|Otro)$/, VERSION = /^\d{1,3}(\.\d{1,3}){1,5}(-[a-z0-9.]{1,12})?\/(amd64|arm64|all)$/;
const IP = /(^|[^\d.])\d{1,3}(\.\d{1,3}){3}($|[^\d.])|([0-9a-f]{1,4}:){2,}|::/i;
const count = (v) => Number.isSafeInteger(v) && v >= 0;

// The problems of one period's record ([] when it is well formed). A closed list of fields: nothing else can be in it.
function recordProblems(r, name, kind) {
  const bad = [];
  if (!r || typeof r !== 'object' || Array.isArray(r)) return [`${name}: not a record`];
  const pair = (v, a, b, what) => {
    if (!v || typeof v !== 'object' || Object.keys(v).sort().join() !== [a, b].sort().join()) { bad.push(`${name}: ${what} isn't { ${a}, ${b} }`); return; }
    if (!count(v[a])) bad.push(`${name}: ${what}.${a} isn't a count`);
    if (!count(v[b]) && !(kind === 'months' && v[b] === null)) bad.push(`${name}: ${what}.${b} isn't a count`);
    else if (v[b] > v[a]) bad.push(`${name}: ${what}: more ${b} than ${a}`);
  };
  const map = (o, key, fn, what) => {
    if (!o || typeof o !== 'object') { bad.push(`${name}: no ${what}`); return; }
    for (const [k, v] of Object.entries(o)) { if (!key.test(k)) bad.push(`${name}: ${what} has "${k.slice(0, 40)}"`); else fn(v, `${what}.${k}`); }
  };
  const extra = Object.keys(r).filter((k) => !['site', 'countries', 'systems', 'updates', 'updateCountries', 'versions'].includes(k));
  if (extra.length) bad.push(`${name}: unknown ${extra.join(', ').slice(0, 80)}`);
  pair(r.site, 'views', 'visitors', 'site');
  pair(r.updates, 'checks', 'computers', 'updates');
  map(r.countries, COUNTRY, (v, w) => pair(v, 'views', 'visitors', w), 'countries');
  map(r.updateCountries, COUNTRY, (v, w) => pair(v, 'checks', 'computers', w), 'updateCountries');
  map(r.systems, SYSTEM, (v, w) => { if (!count(v) && !(kind === 'months' && v === null)) bad.push(`${name}: ${w} isn't a count`); }, 'systems');
  map(r.versions, VERSION, (v, w) => pair(v, 'downloads', 'computers', w), 'versions');
  // an address anywhere but in a version's name (0.8.10.4 looks like one; VERSION says what those can be)
  const { versions, ...rest } = r;
  if (IP.test(JSON.stringify(rest))) bad.push(`${name}: something that looks like an IP address`);
  return bad;
}

// Every problem of the file; with `now`, also the periods that should be there and aren't. []: all is well.
export function checkTotals(t, now = null) {
  const bad = [];
  if (!t || t.version !== 1 || t.timezone !== 'UTC' || !/^\d{4}-\d\d-\d\d$/.test(t.first || '')) return ['not a totals file'];
  const extra = Object.keys(t).filter((k) => !['version', 'timezone', 'first', 'days', 'weeks', 'months', 'lost'].includes(k));
  if (extra.length) bad.push(`unknown ${extra.join(', ').slice(0, 80)}`);
  // periods whose logs were gone before anybody saved them: `save` writes them down, so they are known, not overlooked
  if (!Array.isArray(t.lost) || t.lost.some((x) => !/^((day|week) \d{4}-\d\d-\d\d|month \d{4}-\d\d)$/.test(x))) return [...bad, "lost isn't a list of periods"];
  const lost = new Set(t.lost);
  for (const [name, kind] of KINDS) {
    if (!t[name] || typeof t[name] !== 'object') { bad.push(`no ${name}`); continue; }
    for (const [k, r] of Object.entries(t[name])) {
      if (!(kind === 'month' ? /^\d{4}-\d\d$/ : /^\d{4}-\d\d-\d\d$/).test(k)) bad.push(`${name}: "${k.slice(0, 40)}" isn't a ${kind}`);
      else bad.push(...recordProblems(r, `${kind} ${k}`, name));
    }
    if (now != null) for (const p of duePeriods(kind, t.first, now)) if (!t[name][p.key] && !lost.has(`${kind} ${p.key}`)) bad.push(`${kind} ${p.key} is missing`);
  }
  if (bad.length) return bad;
  // a week or a month against its days: the counts add up; the distinct ones are at least the busiest day's and at most
  // the days' sum. Logs Insights estimates distinct counts of many values, hence the 5 %
  for (const [name, kind] of KINDS.slice(1)) {
    for (const key of Object.keys(t[name])) {
      const p = periodsBetween(kind, at(kind === 'month' ? `${key}-01` : key), at(kind === 'month' ? `${key}-01` : key) + 1)[0];
      if (!p || p.key !== key) { bad.push(`${name}: "${key}" isn't the start of a ${kind}`); continue; }
      const keys = periodsBetween('day', Math.max(p.start, at(t.first)), p.end).map((d) => d.key);
      const days = keys.map((k) => t.days[k]);
      if (days.some((d) => !d)) { if (!keys.some((k) => lost.has(`day ${k}`))) bad.push(`${kind} ${key}: some of its days are missing`); continue; }
      for (const [what, all, one] of [['site', 'views', 'visitors'], ['updates', 'checks', 'computers']]) {
        const r = t[name][p.key][what], sum = (f) => days.reduce((n, d) => n + d[what][f], 0);
        if (sum(all) !== r[all]) bad.push(`${kind} ${p.key}: ${what}.${all} is ${r[all]}, its days add up to ${sum(all)}`);
        if (r[one] === null) continue;
        const top = Math.max(...days.map((d) => d[what][one]));
        if (r[one] < top * 0.95 || r[one] > sum(one) * 1.05) bad.push(`${kind} ${p.key}: ${what}.${one} is ${r[one]}, outside ${top}–${sum(one)}`);
      }
    }
  }
  return bad;
}

// ---- counting ----

const Q = {
  site: `${HUMAN_PAGES} | stats count(*) as n, count_distinct(\`c-ip\`) as u`,
  countries: `${HUMAN_PAGES} | stats count(*) as n, count_distinct(\`c-ip\`) as u by \`c-country\` as k`,
  systems: `${HUMAN_PAGES} | ${OS} | stats count(*) as n, count_distinct(\`c-ip\`) as u by sistema as k`,
  updates: `${CHECK} | stats count(*) as n, count_distinct(\`c-ip\`) as u`,
  updateCountries: `${CHECK} | stats count(*) as n, count_distinct(\`c-ip\`) as u by \`c-country\` as k`,
  versions: `${DEB} | filter paquete = "lordos" | stats count(*) as n, count_distinct(\`c-ip\`) as u by concat(version, "/", arq) as k`,
};
const NAMES = { site: ['views', 'visitors'], countries: ['views', 'visitors'], updates: ['checks', 'computers'], updateCountries: ['checks', 'computers'], versions: ['downloads', 'computers'] };
export const queries = Q;

// One period's record from ask(query, start, end) → [{ n, u, k }]
export function countPeriod(ask, p) {
  const r = {};
  for (const [name, q] of Object.entries(Q)) {
    const rows = ask(`${q} | limit ${ROW_LIMIT}`, p.start, p.end);
    if (rows.length >= ROW_LIMIT) throw new Error(`${p.key}: ${name}: too many rows for one query`);
    const val = (x) => (name === 'systems' ? Number(x.u) : { [NAMES[name][0]]: Number(x.n), [NAMES[name][1]]: Number(x.u) });
    if (name === 'site' || name === 'updates') r[name] = val(rows[0] || { n: 0, u: 0 });
    else {
      r[name] = {};
      const key = { countries: COUNTRY, updateCountries: COUNTRY, systems: SYSTEM, versions: VERSION }[name];
      for (const x of rows) if (x.k !== undefined && (name !== 'versions' || key.test(x.k))) r[name][x.k || '-'] = val(x);
    }
  }
  return r;
}

// A month whose first logs are gone: what adds up, from its days; the distinct counts are null
export function monthFromDays(days) {
  const add = (what, all) => days.reduce((n, d) => n + d[what][all], 0);
  const merge = (what, all, one) => {
    const o = {};
    for (const d of days) for (const [k, v] of Object.entries(d[what])) o[k] = { [all]: (o[k]?.[all] || 0) + v[all], [one]: null };
    return o;
  };
  return {
    site: { views: add('site', 'views'), visitors: null }, countries: merge('countries', 'views', 'visitors'), systems: {},
    updates: { checks: add('updates', 'checks'), computers: null }, updateCountries: merge('updateCountries', 'checks', 'computers'),
    versions: merge('versions', 'downloads', 'computers'),
  };
}

// What `save` would add: { todo: [{ name, kind, period, how }], lost: [text] }. oldest: the first moment whose logs are
// sure to be there still
export function planSave(t, oldest, now) {
  const todo = [], lost = [];
  for (const [name, kind] of KINDS) {
    for (const p of duePeriods(kind, t.first, now)) {
      if (t[name][p.key] || t.lost.includes(`${kind} ${p.key}`)) continue;
      if (Math.max(p.start, at(t.first)) >= oldest) todo.push({ name, kind, period: p, how: 'logs' });
      else if (kind === 'month') todo.push({ name, kind, period: p, how: 'days' });
      else lost.push(`${kind} ${p.key}`);
    }
  }
  return { todo, lost };
}

// ---- AWS ----

const REGION = 'us-east-1';
function deployEnv(...keys) {
  const vals = {};
  if (keys.some((k) => !process.env[k])) {
    const file = process.env.LORDOS_DEPLOY_ENV || path.join(os.homedir(), '.aws', '.lordos-deploy-env');
    try {
      for (const line of fs.readFileSync(file, 'utf8').split('\n')) { const m = /^(LORDOS_[A-Z0-9_]+)=(.*)$/.exec(line.trim()); if (m) vals[m[1]] = m[2]; }
    } catch (e) { /* only the environment counts */ }
  }
  return keys.map((k) => { const v = process.env[k] || vals[k]; if (!v) fail(`${k} is not set (see tools/web/aws-env.sh)`); return v; });
}
function fail(msg) { console.error(`totals.mjs: ${msg}`); process.exit(1); }

function connect() {
  const [PROFILE, GROUP] = deployEnv('LORDOS_AWS_PROFILE', 'LORDOS_STATS_LOG_GROUP');
  const aws = (...args) => {
    const out = execFileSync('aws', ['--profile', PROFILE, '--region', REGION, ...args, '--output', 'json'], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'inherit'] });
    return out.trim() ? JSON.parse(out) : {};
  };
  const group = () => {
    const g = (aws('logs', 'describe-log-groups', '--log-group-name-prefix', GROUP).logGroups || []).find((x) => x.logGroupName === GROUP);
    if (!g) fail(`no log group ${GROUP}`);
    return g;
  };
  // end is exclusive; Logs Insights' own is not, and counts in whole seconds
  const ask = (q, start, end) => {
    const id = aws('logs', 'start-query', '--log-group-name', GROUP, '--start-time', String(start / 1000), '--end-time', String(end / 1000 - 1), '--query-string', q).queryId;
    for (let i = 0; i < 300; i++) {
      const r = aws('logs', 'get-query-results', '--query-id', id);
      if (r.status === 'Complete') return r.results.map((row) => Object.fromEntries(row.map((f) => [f.field, f.value])));
      if (!['Running', 'Scheduled'].includes(r.status)) fail(`a query ended as ${r.status}`);
      Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 1000);
    }
    return fail('a query took over five minutes');
  };
  return { group, ask, setRetention: (days) => aws('logs', 'put-retention-policy', '--log-group-name', GROUP, '--retention-in-days', String(days)) };
}

// ---- commands ----

function readTotals(file) {
  if (!fs.existsSync(file)) return null;
  try { return JSON.parse(fs.readFileSync(file, 'utf8')); } catch (e) { return fail(`${file} isn't JSON; nothing was changed`); }
}
function writeTotals(file, t) {
  const sorted = { ...t };
  for (const [name] of KINDS) sorted[name] = Object.fromEntries(Object.entries(t[name]).sort(([a], [b]) => (a < b ? -1 : 1)));
  const tmp = `${file}.new`;
  const fd = fs.openSync(tmp, 'w', 0o600);
  try { fs.writeSync(fd, `${JSON.stringify(sorted, null, 1)}\n`); fs.fsyncSync(fd); } finally { fs.closeSync(fd); }
  fs.renameSync(tmp, file);
}
const say = (bad) => { for (const b of bad.slice(0, 20)) console.log(`  ${b}`); if (bad.length > 20) console.log(`  … and ${bad.length - 20} more`); };

function save(file, apply, now) {
  const aws = connect();
  const g = aws.group();
  let t = readTotals(file);
  if (t) { const bad = checkTotals(t); if (bad.length) { say(bad); fail(`${file} has problems: nothing was changed`); } }
  // the first day is the group's own first whole or partial one: there was nothing before
  t ||= emptyTotals(dayOf(g.creationTime));
  const oldest = g.retentionInDays ? Math.ceil((now - g.retentionInDays * DAY) / DAY) * DAY : 0;
  const { todo, lost } = planSave(t, oldest, now);
  const n = (kind) => todo.filter((x) => x.kind === kind).length;
  console.log(`${file}: ${n('day')} days, ${n('week')} weeks and ${n('month')} months to count (${todo.filter((x) => x.how === 'logs').length * Object.keys(Q).length} queries)`);
  for (const x of todo.filter((y) => y.how === 'days')) console.log(`  month ${x.period.key}: its first logs are gone, so no distinct visitors or computers; the rest from its days`);
  if (lost.length) { console.log('No longer in the logs, never saved:'); say(lost); }
  if (!apply) { console.log('Dry run: nothing was counted or written. Add --apply to do it.'); return; }
  for (const x of todo) {
    const days = periodsBetween('day', Math.max(x.period.start, at(t.first)), x.period.end).map((d) => t.days[d.key]);
    if (x.how === 'days' && days.some((d) => !d)) { lost.push(`month ${x.period.key}`); continue; }
    t[x.name][x.period.key] = x.how === 'days' ? monthFromDays(days) : countPeriod(aws.ask, x.period);
    writeTotals(file, t);                       // after each one: an interrupted run goes on where it was
  }
  if (lost.length) { t.lost = [...new Set([...t.lost, ...lost])].sort(); writeTotals(file, t); }
  const bad = checkTotals(t, now);
  say(bad);
  if (bad.length) fail('saved, but the checks above fail: look before shortening anything');
  console.log(`Saved and checked: ${Object.keys(t.days).length} days, ${Object.keys(t.weeks).length} weeks, ${Object.keys(t.months).length} months.`);
}

function check(file, now) {
  const t = readTotals(file);
  if (!t) fail(`no ${file}`);
  const bad = checkTotals(t, now);
  say(bad);
  if (bad.length) fail(`${bad.length} problem${bad.length > 1 ? 's' : ''}`);
  console.log(`${file}: ${Object.keys(t.days).length} days, ${Object.keys(t.weeks).length} weeks, ${Object.keys(t.months).length} months, ${t.lost.length ? `${t.lost.length} lost` : 'all there'}, no IP address.`);
  return t;
}

function shorten(file, apply, now) {
  if (!RETENTION_VALUES.includes(RETENTION_DAYS)) fail(`CloudWatch doesn't take ${RETENTION_DAYS} days`);
  const t = check(file, now);
  const aws = connect();
  const g = aws.group();
  if (dayOf(g.creationTime) < t.first) fail(`the logs start on ${dayOf(g.creationTime)}, the file on ${t.first}`);
  if (g.retentionInDays && g.retentionInDays <= RETENTION_DAYS) { console.log(`The logs are already kept ${g.retentionInDays} days: nothing to do.`); return; }
  const cut = dayOf(now - RETENTION_DAYS * DAY);
  console.log(`The logs are kept ${g.retentionInDays || 'forever'}${g.retentionInDays ? ' days' : ''}; with ${RETENTION_DAYS}, everything before ${cut} is deleted for good.`);
  if (RETENTION_DAYS < 31 + SETTLE / DAY) console.log(`With ${RETENTION_DAYS} days, no later month gets its distinct visitors; 60 is the least that keeps them.`);
  if (!apply) { console.log('Dry run: the retention was not changed. Add --apply to do it.'); return; }
  // the days about to go, counted again: the file must say what the logs say
  for (const p of duePeriods('day', t.first, now).filter((x) => x.key <= cut)) {
    for (const what of ['site', 'updates']) {
      const [all] = NAMES[what], r = aws.ask(`${Q[what]} | limit ${ROW_LIMIT}`, p.start, p.end)[0] || { n: 0 };
      if (Number(r.n) !== t.days[p.key][what][all]) fail(`day ${p.key}: the logs have ${r.n} ${all}, the file ${t.days[p.key][what][all]}: the retention was not changed`);
    }
  }
  aws.setRetention(RETENTION_DAYS);
  if (aws.group().retentionInDays !== RETENTION_DAYS) fail('CloudWatch does not report the new retention: look at the log group');
  console.log(`The logs are now kept ${RETENTION_DAYS} days. Publish the legal pages (web/content/legal/) that say so.`);
}

function main(argv) {
  const [cmd, ...rest] = argv;
  let file = null, apply = false;
  for (let i = 0; i < rest.length; i++) {
    if (rest[i] === '--file' && rest[i + 1]) file = path.resolve(rest[++i]);
    else if (rest[i] === '--apply') apply = true;
    else { console.error(`totals.mjs: ${rest[i]}?`); process.exit(2); }
  }
  if (!['save', 'check', 'shorten'].includes(cmd) || !file) { console.error('usage: node tools/web/totals.mjs save|check|shorten --file <totals.json> [--apply]'); process.exit(2); }
  const dir = fs.existsSync(path.dirname(file)) ? fs.realpathSync(path.dirname(file)) : fail(`no folder ${path.dirname(file)}`);
  if (dir === REPO_ROOT || dir.startsWith(REPO_ROOT + path.sep)) fail('the file is private: keep it outside the repository');
  const now = process.env.LORDOS_TOTALS_NOW ? Date.parse(process.env.LORDOS_TOTALS_NOW) : Date.now();       // tests
  if (cmd === 'save') save(file, apply, now); else if (cmd === 'check') check(file, now); else shorten(file, apply, now);
}
if (process.argv[1] && fs.realpathSync(process.argv[1]) === fileURLToPath(import.meta.url)) main(process.argv.slice(2));
