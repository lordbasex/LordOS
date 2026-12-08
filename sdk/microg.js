// microg.js — the microG switch for the person's Android (LordOS-bridge docs/proto/microg-eval.md, approved 2026-12-08:
// opt-in, off by default, M1–M7; the rules are in microgmodel.js). Settings → Android shows its card (and the Store's
// Android section will, once the Android store is in this LordOS). Person-only: the admin action, the Store's install and removal are refused to an
// AI agent's input, and the card is marked never for Hands.
//
//   microgAvailable()          the card is offered: Android is on and the Android store can install from the microG
//                              source (M2; until the store's install path is in this LordOS the card stays hidden, so
//                              "on" is never a switch that can't install anything)
//   setMicrog(on, onStep)      runs microgPlan: the two apps from the microG source, the choice (android-microg), the
//                              restart of a running Android; off always works, even without the store (the choice
//                              first); onStep(name) names the step for the card
import { androidSys, refreshAndroidSys, setAndroidMicrog, restartAndroid } from './androidsys.js';
import { microgPlan, MICROG_SOURCE, MICROG_PACKAGES } from './microgmodel.js';
import { codeError } from './errors.js';

// The Android store's install and removal for the microG source. It answers null while this LordOS has no such path:
// the store (feat/android-store-core/-ui) exposes install(app) and remove(pkg); wiring microG adds an install from the
// microG source (X10+, M2) and adapts this to it, then the card shows by itself.
function storeApi() {
  const s = typeof lord !== 'undefined' && lord.android && lord.android.store ? lord.android.store : null;
  if (!s || typeof s.installFrom !== 'function' || typeof s.remove !== 'function' || typeof s.installed !== 'function') return null;
  try { return (s.repos() || []).some((r) => r && r.id === MICROG_SOURCE) ? s : null; } catch (e) { return null; }
}

export function microgAvailable() {
  const st = androidSys.get();
  return !!(st.installed && st.images && storeApi());
}

function installedPackages(api) {
  try { return (api.installed() || []).map((x) => (typeof x === 'string' ? x : x && x.pkg)).filter((p) => MICROG_PACKAGES.includes(p)); } catch (e) { return []; }
}

export async function setMicrog(on, onStep = () => {}) {
  const api = storeApi();
  const plan = microgPlan(refreshAndroidSys(), !!on, { installed: api ? installedPackages(api) : [], store: !!api });
  if (plan.refused) throw codeError(plan.refused);
  try {
    for (const s of plan.steps) {
      onStep(s.step);
      if (s.step === 'save') await setAndroidMicrog(s.on);
      else if (s.step === 'install') await api.installFrom(MICROG_SOURCE, s.pkg);
      else if (s.step === 'remove') await api.remove(s.pkg);
      else if (s.step === 'restart') { if (refreshAndroidSys().running) await restartAndroid(); }
    }
  } finally { onStep(null); }
  return refreshAndroidSys();
}
