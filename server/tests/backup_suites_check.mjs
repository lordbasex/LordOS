// backup_suites_check.mjs — no test of Backups is left out: each program that server/mk/backup*.mk builds for a test is built by `make test` and run
// there, by its own rule (./$@) or by tests/run_suites.sh; and each test in node is in run_suites.sh or in a .mk. The ones run by hand are below, each with where.
import { readFileSync, readdirSync } from 'node:fs';
const read = (p) => readFileSync(new URL(p, import.meta.url), 'utf8');
const BY_HAND = { 'backup-powerlog-test': 'tests/backup_powerlog.sh, in a virtual machine', 'backup-gate-asan': 'server/mk/backupkeys.mk', 'backup-gate-tsan': 'server/mk/backupkeys.mk',
  'backup-sched-asan': 'server/mk/backupsched.mk', 'backup-sched-tsan': 'server/mk/backupsched.mk' };
const mks = readdirSync(new URL('../mk/', import.meta.url)).filter((f) => /^backup.*\.mk$/.test(f));
const all = [read('../Makefile'), ...mks.map((f) => read(`../mk/${f}`))].join('\n').replace(/\\\n/g, ' ');
const suites = read('run_suites.sh');
const bad = [];
let n = 0;
const lines = all.split('\n');
const wanted = new Set(lines.filter((l) => /^test\s*:/.test(l)).flatMap((l) => l.split(':')[1].split(/\s+/)));
for (let i = 0; i < lines.length; i++) {
  const m = /^build\/((?:backup|bk|age)[a-z0-9-]*(?:test|fuzz|tsan|asan|e2e))\s*:/.exec(lines[i]);
  if (!m || BY_HAND[m[1]]) continue;
  n++;
  let runs = false;
  for (let k = i + 1; lines[k]?.startsWith('\t'); k++) if (/\.\/\$@/.test(lines[k])) runs = true;
  if (!wanted.has(`build/${m[1]}`) && !suites.includes(`make build/${m[1]}`)) bad.push(`build/${m[1]}: \`make test\` doesn't build it`);
  if (!runs && !new RegExp(`build/${m[1]}(?![a-z0-9-])`).test(suites)) bad.push(`build/${m[1]}: nothing runs it`);
}
for (const f of readdirSync(new URL('.', import.meta.url)).filter((x) => /^backup_.*_(test|scene|check)\.mjs$/.test(x))) { n++; if (!suites.includes(f) && !all.includes(f)) bad.push(`tests/${f}: nothing runs it`); }
for (const f of mks) if (!read('../Makefile').includes('mk/*.mk') && !read('../Makefile').includes(f)) bad.push(`mk/${f}: the Makefile doesn't read it`);
if (bad.length) { console.error(bad.join('\n')); process.exit(1); }
console.log(`backup-suites-check: ${n} tests, none left out`);
