// jobbar_test.mjs — what the bar of a copy says (sdk/jobbar.js, 2026-12-24): how much is written, a slow disk, a cancel heard
// at once and only once, and why a job failed.
import { createJobTrack, jobBar, jobErrorText, STILL_MS, CANCEL_WAIT_MS } from '../../sdk/jobbar.js';

let ok = 0, bad = 0;
const eq = (label, got, want) => {
  if (JSON.stringify(got) === JSON.stringify(want)) ok++;
  else { bad++; console.log(`FAIL ${label}: ${JSON.stringify(got)} != ${JSON.stringify(want)}`); }
};
let now = 1000;
const t = (k, p) => (p ? `${k}(${Object.values(p).join('/')})` : k);
const opts = () => ({ t, formatBytes: (n) => `${n}B`, basename: (p) => p.split('/').pop(), now });
const job = (o) => ({ id: 1, src: '/h/Big.img', dst: '/m/Big.img', move: false, done: false, bytes: 0, total: 0, cancelling: false, ...o });

const tr = createJobTrack(() => now);
eq('no job: no bar', jobBar(undefined, opts()), null);
eq('at the start', jobBar(tr.see([job()])[0], opts()), { label: 'files.job.copying(Big.img)', detail: '', fraction: 0, cancelling: false });
eq('a move says so', jobBar(tr.see([job({ move: true })])[0], opts()).label, 'files.job.moving(Big.img)');
now += 100;
eq('how much of it', jobBar(tr.see([job({ bytes: 25, total: 100 })])[0], opts()), { label: 'files.job.copying(Big.img)', detail: 'files.job.progress(25B/100B)', fraction: 0.25, cancelling: false });
now += STILL_MS + 1;
eq('nothing more for a while: the disk is still writing', jobBar(tr.see([job({ bytes: 25, total: 100 })])[0], opts()).detail, 'files.job.progress(25B/100B) · files.job.stillWriting');
eq('it goes on', jobBar(tr.see([job({ bytes: 30, total: 100 })])[0], opts()).detail, 'files.job.progress(30B/100B)');
eq('more than was counted is all of it', jobBar(tr.see([job({ bytes: 130, total: 100 })])[0], opts()).fraction, 1);
eq('a move waiting for the disk says so at once', jobBar(tr.see([job({ move: true, bytes: 100, total: 100, flushing: true })])[0], opts()).detail, 'files.job.progress(100B/100B) · files.job.stillWriting');
eq('✕: heard', tr.cancel(1), true);
eq('said at once, before lord-server answers', jobBar(tr.see([job({ bytes: 30, total: 100 })])[0], opts()), { label: 'files.job.cancelling', detail: '', fraction: 0.3, cancelling: true });
eq('✕ again: nothing', tr.cancel(1), false);
now += CANCEL_WAIT_MS + 1;
eq('it takes long: what it waits for', jobBar(tr.see([job({ bytes: 30, total: 100, cancelling: true })])[0], opts()).detail, 'files.job.cancelWait');
eq('a cancel from elsewhere shows too', jobBar(createJobTrack(() => now).see([job({ cancelling: true })])[0], opts()).cancelling, true);
tr.see([]);
eq('the next job starts clean', [tr.see([job()])[0].cancelling, tr.cancel(1)], [false, true]);

const parse = (l) => { const [code, ...r] = l.split(' '); return code.includes('.') ? { code, params: Object.fromEntries(r.map((x) => x.split('='))) } : null; };
const text = (x) => (typeof x === 'string' ? x : `${x.code}${JSON.stringify(x.params)}`);
const why = (l) => jobErrorText(l, { parse, text, formatBytes: (n) => `${n}B` });
eq('sizes are read as sizes', why('fs.noRoom need=700 free=12'), 'fs.noRoom{"need":"700B","free":"12B"}');
eq('a name stays a name', why('fs.fat32TooLarge name=123 size=5'), 'fs.fat32TooLarge{"name":"123","size":"5B"}');
eq('a cancel is no error', why('sys.errno errno=ECANCELED'), null);
eq('another errno is', why('sys.errno errno=ENOSPC'), 'sys.errno{"errno":"ENOSPC"}');
eq('text that is no code', why('oops'), 'oops');

console.log(`jobbar-test: ${ok} ok, ${bad} failed`);
if (bad) process.exit(1);
