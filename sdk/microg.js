// microg.js — the microG switch for the person's Android (LordOS-bridge docs/proto/microg-eval.md, approved 2026-12-08:
// opt-in, off by default, M1–M7; the rules are in microgmodel.js). Settings → Android shows its card; the Store's Android
// section points there. Person-only: the admin action and the Store's job are refused to an AI agent's input (and the
// Store's job outside a real person's click), and the card is marked never for Hands.
//
//   microgAvailable()          the card is offered: Android is on, the Android store has microG's job, and the installed
//                              lord-droid knows --microg (lord.android.state().microgSupported)
//   setMicrog(on, onStep)      CALL IT FROM THE CONFIRMATION'S CLICK, SYNCHRONOUSLY: its first store step is issued before
//                              anything is awaited (lord-server takes the Store's jobs only in a person's click). On: the
//                              job installs microG Services and Companion from microG's own repository, then the choice
//                              (android-microg on), then Android restarts; off: the choice off, the job removes them,
//                              Android restarts. onStep(name) names the step for the card. While microG is on, on again
//                              is its update: the job installs the newest compatible versions from microG's repository
import { androidSys, refreshAndroidSys, setAndroidMicrog, restartAndroid } from './androidsys.js';
import { microgPlan } from './microgmodel.js';
import { microg as storeMicrog, microgAvailableNative, state as storeState } from './androidstore.js';
import { codeError } from './errors.js';

export function microgAvailable() {
  const st = androidSys.get();
  return !!(st.installed && st.images && st.microgSupported && microgAvailableNative());
}

// the store job's end (sdk/androidstore.js's pump follows lord.android.store.take())
function jobEnd(id) {
  return new Promise((resolve, reject) => {
    const check = () => {
      const m = storeState.get().microg;
      if (!m || m.job !== id || m.state === 'progress') return false;
      off();
      if (m.state === 'done') resolve(); else reject(codeError(m.error || 'android.installFailed'));
      return true;
    };
    const off = storeState.subscribe(check);
    check();
  });
}

function startJob(on) {
  const id = storeMicrog(on);
  if (!id) throw codeError((storeState.get().microg && storeState.get().microg.error) || 'android.busy');
  return id;
}

export async function setMicrog(on, onStep = () => {}) {
  const plan = microgPlan(refreshAndroidSys(), !!on, { store: microgAvailableNative() });
  if (plan.refused) throw codeError(plan.refused);
  // the store's job goes out in this dispatch: on, it is the first step; off, right after the choice's request is sent
  let job = 0, saved = null, jobErr = null;
  if (plan.steps[0].step === 'install') job = startJob(true);
  else {
    saved = setAndroidMicrog(false);
    // the choice goes off whatever happens here; a removal that can't start is said once the rest is done
    if (plan.steps[1] && plan.steps[1].step === 'remove') { try { job = startJob(false); } catch (e) { jobErr = e; } }
  }
  try {
    for (const s of plan.steps) {
      onStep(s.step);
      if (s.step === 'install' || s.step === 'remove') { if (job) await jobEnd(job); }
      else if (s.step === 'save') await (saved || setAndroidMicrog(s.on));
      else if (s.step === 'restart') { if (refreshAndroidSys().running) await restartAndroid(); }
    }
  } finally { onStep(null); }
  if (jobErr) throw jobErr;
  return refreshAndroidSys();
}
