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
eq('on, stopped: installs first, then the choice, then a restart if the installs started Android', M.microgPlan(st, true, S).steps,
  [{ step: 'install', pkg: 'com.google.android.gms' }, { step: 'install', pkg: 'com.android.vending' }, { step: 'save', on: true }, { step: 'restart' }]);
eq('on, running: restart last', M.microgPlan({ ...st, running: true }, true, { ...S, installed: ['com.google.android.gms'] }).steps,
  [{ step: 'install', pkg: 'com.android.vending' }, { step: 'save', on: true }, { step: 'restart' }]);
eq('off: the choice first, restart, then removals', M.microgPlan({ ...st, running: true }, false, { ...S, installed: ['com.google.android.gms', 'com.android.vending', 'org.other'] }).steps,
  [{ step: 'save', on: false }, { step: 'restart' }, { step: 'remove', pkg: 'com.android.vending' }, { step: 'remove', pkg: 'com.google.android.gms' }]);
eq('off without the store: the choice only', M.microgPlan({ ...st, running: true }, false, { installed: ['com.google.android.gms'] }).steps,
  [{ step: 'save', on: false }, { step: 'restart' }]);
eq('off without Android installed still clears', M.microgPlan({ installed: false, images: false }, false).steps, [{ step: 'save', on: false }, { step: 'restart' }]);
eq('off with nothing installed: only the choice', M.microgPlan(st, false, S).steps, [{ step: 'save', on: false }, { step: 'restart' }]);
eq('off never removes another package', M.microgPlan(st, false, { ...S, installed: ['com.google.android.gsf', 'org.fdroid.fdroid'] }).steps,
  [{ step: 'save', on: false }, { step: 'restart' }]);
eq('garbage installed list', M.microgPlan(st, true, { ...S, installed: 'com.google.android.gms' }).steps.length, 4);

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
