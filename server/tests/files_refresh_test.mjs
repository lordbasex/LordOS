// files_refresh_test.mjs — apps/files/refresh.js: what Files' Refresh asks for and when it is done (GitHub #602).
import { askRefresh, cloudAnswered, MAX_REFRESH, REFRESH_WAIT_MS } from '../../apps/files/refresh.js';

let n = 0, bad = 0;
const eq = (what, got, want) => { n++; const a = JSON.stringify(got), b = JSON.stringify(want); if (a !== b) { bad++; console.log(`✗ ${what}: ${a}, expected ${b}`); } };
const work = { id: 'c1', mount: '/h/Cloud/Work', listed: 4 }, home = { id: 'c2', mount: '/h/Cloud/Home' };
const of = (d) => [work, home].find((a) => d.startsWith(a.mount)) || null;

eq('local folders are just listed, each once', askRefresh(['/h', '/h/a', '/h/a'], of, 1), { local: ['/h', '/h/a'], cloud: [], upto: {}, at: 1 });
const ask = askRefresh(['/h/Cloud/Work', '/h/Cloud/Work/a', '/h/Cloud/Home', '/h/x'], of, 1000);
eq('a Cloud account is asked, and answers once per folder', ask, { local: ['/h/x'], cloud: ['/h/Cloud/Work', '/h/Cloud/Work/a', '/h/Cloud/Home'], upto: { c1: 6, c2: 1 }, at: 1000 });
eq('not answered', cloudAnswered(ask, [work, home], 2000), false);
eq('one folder of two', cloudAnswered(ask, [{ ...work, listed: 5 }, { ...home, listed: 1 }], 2000), false);
eq('both, and the other account', cloudAnswered(ask, [{ ...work, listed: 6 }, { ...home, listed: 1 }], 2000), true);
eq('an account taken out or turned off meanwhile', cloudAnswered(ask, [{ ...work, listed: 7 }], 2000), true);
eq('no answer at all: not for ever', cloudAnswered(ask, [work, home], 1000 + REFRESH_WAIT_MS), true);
const many = askRefresh(Array.from({ length: 40 }, (_, i) => `/h/Cloud/Work/${i}`), of, 0);
eq('no more folders than lord-server keeps waiting', [many.cloud.length, many.upto.c1], [MAX_REFRESH, 4 + MAX_REFRESH]);
console.log(`files-refresh: ${n} checks, ${bad} failures`);
process.exit(bad ? 1 : 0);
