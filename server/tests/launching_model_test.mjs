// launching_model_test.mjs — sdk/launchingmodel.js: which apps are being opened, for the Dock (GitHub #484).
//   node tests/launching_model_test.mjs   (from server/)
import * as M from '../../sdk/launchingmodel.js';
let n = 0, bad = 0;
const eq = (what, a, b) => { n++; if (JSON.stringify(a) !== JSON.stringify(b)) { bad++; console.log(`FAIL ${what}: ${JSON.stringify(a)}, not ${JSON.stringify(b)}`); } };
const C = 'desktop:chromium', W = 'web:mail', F = 'flatpak:org.gimp.GIMP';
const T = 1e6;

let m = M.openingBegin({}, C, [], T);
eq('a Linux app started', m, { [C]: T });
eq('a Flatpak and a web app too', Object.keys(M.openingBegin(M.openingBegin({}, F, [], T), W, [], T)), [F, W]);
eq('not a LordOS app, which opens at once', M.openingBegin({}, 'notes', [], T), {});
eq('nor one that has a window already', M.openingBegin({}, C, [C], T), {});
eq('started again: from now', M.openingBegin(m, C, [], T + 5000), { [C]: T + 5000 });

eq('another app\'s window changes nothing (the same map)', M.openingSettle(m, { fresh: ['notes', 'desktop:gimp'], open: ['notes', 'desktop:gimp'], now: T + 9000 }) === m, true);
eq('its window ends it', M.openingSettle(m, { fresh: [C], open: [C], now: T + 12000 }), {});
eq('a start of 20 s is shown all along', M.openingSettle(m, { open: [], now: T + 20000 }), { [C]: T });
eq('an app that shows no window isn\'t for ever', M.openingSettle(m, { open: [], now: T + M.OPENING_MS }), {});
eq('the clock set back ends it, not leaves it for hours', M.openingSettle(m, { open: [], now: T - 1 }), {});

m = M.openingBegin(M.openingBegin({}, C, [], T), F, [], T + 1000);
eq('a window that names no app ends the oldest', M.openingSettle(m, { fresh: ['linux:Weird'], open: ['linux:Weird'], now: T + 2000 }), { [F]: T + 1000 });
eq('one that was there already ends none', M.openingSettle(m, { fresh: [], open: ['linux:Weird'], now: T + 2000 }) === m, true);
eq('two of them end both', M.openingSettle(m, { fresh: ['linux:a', 'linux:b'], open: ['linux:a', 'linux:b'], now: T + 2000 }), {});
eq('a machine\'s guest window isn\'t one of them', M.openingSettle(m, { fresh: ['vm:x:y'], open: ['vm:x:y'], now: T + 2000 }) === m, true);

eq('no wait with nothing opening', M.openingWait({}, T), null);
eq('waits for the oldest', M.openingWait(m, T + 4000), M.OPENING_MS - 4000);
eq('never a negative wait', M.openingWait(m, T + 10 * M.OPENING_MS), 0);

console.log(`launching-model: ${n - bad}/${n} ok`);
process.exit(bad ? 1 : 0);
