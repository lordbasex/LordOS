// android_microg_model_test.mjs — microG's rules (sdk/microgmodel.js; LordOS-bridge docs/proto/microg-eval.md, M2–M6):
// the two packages and microG's certificate, the plan of the switch (off by default, refused while Google Play is there,
// the order of its steps), the background reason (M5) and the hosts the network view names (M6).
//
//   node tests/android_microg_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const M = await import(path.join(here, '../../sdk/microgmodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};

eq('packages', M.MICROG_PACKAGES, ['com.google.android.gms', 'com.android.vending']);
eq('frozen list', Object.isFrozen(M.MICROG_PACKAGES), true);
eq('microG cert', M.MICROG_CERT_SHA256, '9bd06727e62796c0130eb6dab39b73157451582cbd138e86c468acc395d14165');
eq('the Google cert is not microG\'s', M.GOOGLE_FAKE_CERT_SHA256 !== M.MICROG_CERT_SHA256, true);
eq('isMicrogPackage', ['com.google.android.gms', 'com.android.vending', 'com.google.android.gsf', 'com.google.android.gms.x', ''].map(M.isMicrogPackage),
  [true, true, false, false, false]);

const st = { installed: true, images: true, running: false };
const S = { store: true };
eq('on needs Android on', M.microgPlan({ installed: false, images: true }, true, S), { refused: 'android.notInstalled' });
eq('on needs images', M.microgPlan({ installed: true, images: false }, true, S), { refused: 'android.notInstalled' });
eq('on needs the store', M.microgPlan(st, true), { refused: 'android.microgUnavailable' });
eq('M3: refused with Google Play', M.microgPlan({ ...st, gapps: true }, true, S), { refused: 'android.microgGapps' });
eq('M3: turning off still works with Google Play', !!M.microgPlan({ ...st, gapps: true }, false, S).steps, true);
eq('on: the job installs first, then the choice, then the restart', M.microgPlan(st, true, S).steps,
  [{ step: 'install' }, { step: 'save', on: true }, { step: 'restart' }]);
eq('on, running: the same order', M.microgPlan({ ...st, running: true }, true, S).steps,
  [{ step: 'install' }, { step: 'save', on: true }, { step: 'restart' }]);
eq('off: the choice first, then the job, then the restart', M.microgPlan({ ...st, running: true }, false, S).steps,
  [{ step: 'save', on: false }, { step: 'remove' }, { step: 'restart' }]);
eq('off without the store: the choice and the restart', M.microgPlan(st, false).steps, [{ step: 'save', on: false }, { step: 'restart' }]);
eq('off without Android installed still clears', M.microgPlan({ installed: false, images: false }, false).steps, [{ step: 'save', on: false }, { step: 'restart' }]);
eq('the first step of on talks to the store (issued in the click)', M.microgPlan(st, true, S).steps[0].step, 'install');

// QA ws239 M-3: what "off" left, and the card's outcome (never silent, always the true state)
const rec = { 'com.google.android.gms': { versionCode: 1, repo: 'microg' }, 'com.android.vending': { versionCode: 2, repo: 'microg' },
  'org.fdroid.fdroid': { versionCode: 3, repo: 'fdroid' } };
eq('leftovers: microG\'s two from microG\'s repository', M.microgLeftovers(rec), ['com.google.android.gms', 'com.android.vending']);
eq('leftovers: one left', M.microgLeftovers({ 'com.android.vending': { repo: 'microg' } }), ['com.android.vending']);
eq('leftovers: the same names from another repository are not microG\'s', M.microgLeftovers({ 'com.android.vending': { repo: 'fdroid' } }), []);
eq('leftovers: garbage', [M.microgLeftovers(null), M.microgLeftovers([]), M.microgLeftovers('x')], [[], [], []]);
eq('off, all removed', M.microgOutcome({ mode: 'off' }), { ok: true, key: 'android.microg.offDone' });
eq('off, Companion refused: said, listed', M.microgOutcome({ mode: 'off', error: 'android.removeRefused', leftovers: ['com.android.vending'] }),
  { ok: false, key: 'android.microg.offLeft', code: 'android.removeRefused', leftovers: ['com.android.vending'] });
eq('off, leftovers without an error are still said', M.microgOutcome({ mode: 'off', leftovers: ['com.google.android.gms'] }).ok, false);
eq('off, the restart failed', M.microgOutcome({ mode: 'off', error: 'android.startFailed' }), { ok: false, key: 'android.microg.offFailed', code: 'android.startFailed' });
eq('on failed: off, said', M.microgOutcome({ mode: 'on', error: 'android.notRunning' }), { ok: false, key: 'android.microg.onFailed', code: 'android.notRunning' });
eq('on', M.microgOutcome({ mode: 'on' }), { ok: true, key: 'android.microg.onDone' });
// QA M-2: an update with nothing newer says so; a failed one is said
eq('update: up to date', M.microgOutcome({ mode: 'update', phase: 'uptodate' }), { ok: true, key: 'android.microg.upToDate' });
eq('update: updated', M.microgOutcome({ mode: 'update' }), { ok: true, key: 'android.microg.updated' });
eq('update: unconfirmed is said', M.microgOutcome({ mode: 'update', error: 'android.installUnconfirmed' }),
  { ok: false, key: 'android.microg.updateFailed', code: 'android.installUnconfirmed' });

// M5
eq('no reason', M.keepsAndroidRunning({ background: [], microgPush: false }, true), false);
eq('an app allowed', M.keepsAndroidRunning({ background: ['org.x.y'] }, false), true);
eq('microG push while on', M.keepsAndroidRunning({ background: [], microgPush: true }, true), true);
eq('microG push while off: no', M.keepsAndroidRunning({ background: [], microgPush: true }, false), false);
eq('push must be exactly true', M.keepsAndroidRunning({ background: [], microgPush: 'yes' }, true), false);
eq('no prefs', M.keepsAndroidRunning(null, true), false);

// M6
eq('push host', M.microgHost('mtalk.google.com')?.use, 'push');
eq('trailing dot, case', M.microgHost('MTALK.google.com.')?.host, 'mtalk.google.com');
eq('check-in host', M.microgHost('android.clients.google.com')?.use, 'checkin');
eq('not a suffix match', M.microgHost('evil.mtalk.google.com'), null);
eq('not a prefix match', M.microgHost('mtalk.google.com.evil.example'), null);
eq('empty', M.microgHost(''), null);
eq('push ports', M.microgHost('mtalk.google.com').ports, [5228, 443]);

console.log(`android-microg-model: ${n - bad}/${n} ok`);
if (bad) process.exit(1);
