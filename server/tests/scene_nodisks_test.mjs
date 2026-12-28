// scene_nodisks_test.mjs — tests/scene_nodisks.js leaves no disk of the machine in what a scene sees, and every script that puts
// something around the desktop's bundle has it first. node server/tests/scene_nodisks_test.mjs
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const code = fs.readFileSync(path.join(here, 'scene_nodisks.js'), 'utf8');
let ok = 0;
const check = (what, cond, more = '') => { if (cond) ok++; else { console.log(`FAIL ${what} ${more}`); process.exitCode = 1; } };

const REAL = 'PRIVATE';         // in every name and path of the made-up machine
function machine(frozen, disks) {
  const at = (n, p) => ({ name: n, path: p, mountpoint: p, fs: 'ext4', total: 9, free: 1 });
  const all = [at(REAL, `/media/ana/${REAL}`), at('In', '/tmp/s/home/In'), at('STICK', '/media/ana/STICK')];
  const o = {
    fs: { home: () => '/tmp/s/home', volumes: () => all, mounts: () => [{ path: '/' }, ...all], list: () => ['kept'] },
    disks: { list: () => [{ name: 'sda', model: REAL, partitions: [at(REAL, '/')] }, { name: 'sdb', model: 'Stick', partitions: [all[2]] }], tools: () => ({ smartctl: true }) },
    clean: { volumes: () => [{ id: 'system', path: '/' }, { id: 'v1', path: `/media/ana/${REAL}` }] },
    safe: { list: () => [{ path: `/media/ana/${REAL}.lordsafe`, mount: `/run/${REAL}` }] },
    monitor: { sample: () => ({ t: 1, disk: { read: 5, write: 6, disks: [['sda', REAL]] } }), diskTemps: () => ({ t: 1, disks: [{ model: REAL }] }) },
    sysinfo: { report: () => ({ cpu: 'x', storage: [{ model: REAL }] }), markdown: () => `| sda | ${REAL} |` },
  };
  if (frozen) for (const x of Object.values(o)) for (const k of Object.keys(x)) Object.defineProperty(x, k, { writable: false });      // configurable, as a native's
  const g = { lord: o };
  if (disks) g.SCENE_DISKS = disks;
  vm.runInNewContext(code, vm.createContext(g));
  const L = o;
  return { L, all: JSON.stringify([L.fs.volumes(), L.fs.mounts(), L.disks.list(), L.clean.volumes(), L.safe.list(), L.monitor.sample(), L.monitor.diskTemps(), L.sysinfo.report(), L.sysinfo.markdown()]) };
}
for (const frozen of [false, true]) {
  const { L, all } = machine(frozen);
  check('nothing of the machine', !all.includes(REAL) && !all.includes('STICK') && L.disks.list().length === 0, all);
  check('what is the scene\'s own stays', L.fs.volumes().length === 1 && L.fs.volumes()[0].name === 'In' && L.fs.mounts().length === 2 && L.clean.volumes().length === 1);
  check('and the rest', L.monitor.sample().disk.read === 5 && L.sysinfo.report().cpu === 'x' && L.fs.list()[0] === 'kept' && L.disks.tools().smartctl);
  const one = machine(frozen, ['STICK']);
  check('a test disk that is named', !one.all.includes(REAL) && one.L.fs.volumes().length === 2 && one.L.disks.list().length === 1 && one.L.disks.list()[0].name === 'sdb', one.all);
}
check('an empty name lets nothing in', !machine(false, ['']).all.includes(REAL));

// a line that joins files into a bundle, with a driver or a pre.js of its own
let scripts = 0;
for (const f of fs.readdirSync(here).filter((x) => x.endsWith('.sh'))) {
  for (const line of fs.readFileSync(path.join(here, f), 'utf8').split('\n')) {
    if (!/\bcat\b[^#]*(pre\.js|driver\.js|bundle\.js"? -)/.test(line) || /^\s*#|cat >/.test(line)) continue;
    if (f === 'app_scene_headless.sh' && line.includes('themes/$THEME/theme.bundle.js')) continue;      // (the end of the same file: its pre.js line has it)
    scripts++;
    check(`${f}: scene_nodisks.js goes first`, /cat tests\/scene_nodisks\.js /.test(line), line.trim());
  }
}
check('the scripts were found', scripts >= 17, scripts);
console.log(`scene-nodisks-test: ${ok} checks${process.exitCode ? ', FAILED' : ', ok'}`);
