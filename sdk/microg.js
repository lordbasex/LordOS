// microg.js — the microG switch for the person's Android (LordOS-bridge docs/proto/microg-eval.md, approved 2026-12-08:
// opt-in, off by default, M1–M7; the rules are in microgmodel.js). Settings → Android shows its card; the Store's Android
// section points there. Person-only: the admin action and the Store's job are refused to an AI agent's input (and the
// Store's job outside a real person's click), and the card is marked never for Hands.
//
//   microgAvailable()          the card is offered: Android is on, the Android store has microG's job, and the installed
//                              lord-droid can run the whole switch (lord.android.state().microgSupported: --microg and
//                              removing microG Companion)
//   microgLeftoversNow()       microG's apps the Store installed and still has (the card lists them after "off")
//   setMicrog(mode, onStep)    CALL IT FROM THE CLICK, SYNCHRONOUSLY: its store job is issued before anything is awaited
//                              (lord-server takes the Store's jobs only in a person's click). mode:
//                                'on'      the job installs both apps, then the choice (android-microg on), then Android
//                                          restarts
//                                'off'     the choice off and the job removing both go out together; Android restarts
//                                          whatever the removal gave; anything left is said and listed (QA M-3)
//                                'update'  only what is older than microG's newest ("up to date" when nothing is)
//                                'remove'  the removal again (the leftovers' Retry)
//                              → microgOutcome(...) ({ ok, key, code, leftovers }); a step that failed doesn't throw:
//                              the outcome says what is true now. onStep(name) names the step for the card.
import { androidSys, refreshAndroidSys, setAndroidMicrog, restartAndroid } from './androidsys.js';
import { microgPlan, microgLeftovers, microgOutcome } from './microgmodel.js';
import { microg as storeMicrog, microgAvailableNative, state as storeState } from './androidstore.js';

export function microgAvailable() {
  const st = androidSys.get();
  return !!(st.installed && st.images && st.microgSupported && microgAvailableNative());
}

export function microgLeftoversNow() {
  try { return microgLeftovers(lord.android.store.installed()); } catch (e) { return []; }
}

// the store job's end (sdk/androidstore.js's pump follows lord.android.store.take()) → { error, phase }
function jobEnd(id) {
  return new Promise((resolve) => {
    let off = null;
    const check = () => {
      const m = storeState.get().microg;
      if (!m || m.job !== id || m.state === 'progress') return false;
      if (off) off();
      resolve({ error: m.state === 'done' ? '' : (m.error || 'android.installFailed'), phase: m.phase || '' });
      return true;
    };
    off = storeState.subscribe(check);
    check();
  });
}

function startJob(what) {
  const id = storeMicrog(what);
  if (!id) return { id: 0, error: (storeState.get().microg && storeState.get().microg.error) || 'android.busy' };
  return { id, error: '' };
}

const codeOf = (e) => (e && (e.code || e.message)) || 'android.microgFailed';
const restartIfRunning = async () => { try { if (refreshAndroidSys().running) await restartAndroid(); return ''; } catch (e) { return codeOf(e); } };

export async function setMicrog(mode, onStep = () => {}) {
  const store = microgAvailableNative();
  try {
    if (mode === 'update' || mode === 'remove') {
      const j = startJob(mode === 'update' ? 'update' : false);            // in the click: nothing before it
      if (j.error) return microgOutcome({ mode: mode === 'update' ? 'update' : 'off', error: j.error, leftovers: microgLeftoversNow() });
      onStep(mode === 'update' ? 'install' : 'remove');
      const r = await jobEnd(j.id);
      if (mode === 'update') return microgOutcome({ mode, error: r.error, phase: r.phase });
      onStep('restart');
      const re = await restartIfRunning();
      return microgOutcome({ mode: 'off', error: r.error || re, leftovers: microgLeftoversNow() });
    }
    const plan = microgPlan(refreshAndroidSys(), mode === 'on', { store });
    if (plan.refused) return microgOutcome({ mode, error: plan.refused, leftovers: microgLeftoversNow() });
    if (mode === 'on') {
      const j = startJob(true);                                           // in the click: nothing before it
      if (j.error) return microgOutcome({ mode, error: j.error });
      onStep('install');
      const r = await jobEnd(j.id);
      if (r.error) return microgOutcome({ mode, error: r.error });       // nothing saved: microG stays off
      onStep('save');
      try { await setAndroidMicrog(true); } catch (e) { return microgOutcome({ mode, error: codeOf(e) }); }
      onStep('restart');
      const re = await restartIfRunning();
      return microgOutcome({ mode, error: re });
    }
    // off: the choice's request and the removal job leave in this same click; the restart comes whatever they gave
    const saved = setAndroidMicrog(false).then(() => '', (e) => codeOf(e));
    const j = store ? startJob(false) : { id: 0, error: '' };
    onStep('remove');
    const saveErr = await saved;
    const r = j.id ? await jobEnd(j.id) : { error: j.error, phase: '' };
    onStep('restart');
    const re = await restartIfRunning();
    return microgOutcome({ mode: 'off', error: saveErr || r.error || re, leftovers: microgLeftoversNow() });
  } finally {
    onStep(null);
    refreshAndroidSys();
  }
}
