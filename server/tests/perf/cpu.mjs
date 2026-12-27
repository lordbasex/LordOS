// cpu.mjs PID OUT — perf_headless.sh's CPU sampler: every 250 ms until the process ends, a line with the clock (ms), the
// main thread's CPU ticks and the whole process's (/proc/PID/task/PID/stat, /proc/PID/stat; 100 ticks a second).
import fs from 'node:fs';
const [pid, out] = process.argv.slice(2);
const ticks = (file) => { const s = fs.readFileSync(file, 'utf8'); const f = s.slice(s.lastIndexOf(')') + 2).split(' '); return Number(f[11]) + Number(f[12]); };
const timer = setInterval(() => {
  try { fs.appendFileSync(out, `${Date.now()} ${ticks(`/proc/${pid}/task/${pid}/stat`)} ${ticks(`/proc/${pid}/stat`)}\n`); } catch (e) { clearInterval(timer); }
}, 250);
