// androidgpumodel.js — Android on the computer's graphics card: the rules, pure (docs/ANDROID-GPU.md; sdk/androidsys.js
// runs them; tests: server/tests/android_gpu_model_test.mjs).
//
//   the card     the one this desktop renders on, when lord.android.state().gpu offers it (server/src/droid/droid_gpu.h);
//                android-start gets it as "gpu=renderD<n>". Without that word Android draws with the processor
//   the choice   settings.android.gpu: 'card' (the default) or 'cpu' (Settings → Android → Graphics)
//   the way back a start with the card is watched. Android gone, its launcher not up in GPU_READY_MS, or its system
//                services down GPU_DROPS times, or its System UI (the first of its programs that draws) started again
//                GPU_UI_CHANGES times, before all of it stays up GPU_SETTLE_MS; or, at any time, lord-server couldn't import
//                GPU_REFUSED of its buffers (its windows would stay empty): Android is stopped and started once
//                without the card. Only when that start works is the card to blame: it is remembered (gpuFailed) for that
//                card and those images, and not tried again until either changes or the person asks
//   a hang       settings.android.gpuTry counts the starts with the card that never got an answer (the computer or the
//                session went down with them): after GPU_TRIES of them the card counts as failed too
export const GPU_READY_MS = 180000;
export const GPU_GONE_MS = 1500;
export const GPU_SETTLE_MS = 30000;
export const GPU_DROPS = 2;
export const GPU_UI_CHANGES = 3;
export const GPU_REFUSED = 2;
export const GPU_TRIES = 2;

const CARD_RE = /^[a-z0-9_-]{1,24}:[0-9a-f]{1,8}:[0-9a-f]{1,8}$/;
const IMAGE_RE = /^[0-9]{1,20}(-[0-9]{1,20}){3}$/;
const RENDER_RE = /^renderD(12[89]|1[3-9][0-9]|2[0-4][0-9]|25[0-5])$/;
export const androidRenderOk = (v) => typeof v === 'string' && RENDER_RE.test(v);
export const androidGpuChoice = (v) => (v === 'cpu' ? 'cpu' : 'card');

// a remembered { card, image, … } as saved, or null when it isn't one
export function gpuMark(v) {
  if (!v || typeof v !== 'object' || !CARD_RE.test(String(v.card)) || !IMAGE_RE.test(String(v.image))) return null;
  const n = Number(v.n);
  return { card: v.card, image: v.image, ...(Number.isInteger(n) && n > 0 && n < 100 ? { n } : {}) };
}
const same = (m, card, image) => !!m && m.card === card && m.image === image;

// What the next start gives Android: { render, card, image, why }. render '' is the processor, and why says the reason:
// 'choice' (the person's), 'failed' (this card didn't work with these images), or the offer's own ('gpu', 'software',
// 'node', 'driver'; an older lord-server that offers nothing: 'gpu')
export function gpuPlan({ offer, imageId, choice, failed, tried } = {}) {
  const o = offer && typeof offer === 'object' ? offer : {};
  const no = (why) => ({ render: '', card: '', image: '', why });
  if (!androidRenderOk(o.render) || !CARD_RE.test(String(o.card)) || !IMAGE_RE.test(String(imageId))) {
    return no(['software', 'node', 'driver'].includes(o.why) ? o.why : 'gpu');
  }
  if (androidGpuChoice(choice) === 'cpu') return no('choice');
  const t = gpuMark(tried);
  if (same(gpuMark(failed), o.card, imageId) || (same(t, o.card, imageId) && (t.n || 0) >= GPU_TRIES)) return { ...no('failed'), card: o.card, image: imageId };
  return { render: o.render, card: o.card, image: imageId, why: '' };
}
// the gpuTry to save before a start with the card
export function gpuTryNext(tried, { card, image }) {
  const t = gpuMark(tried);
  return { card, image, n: same(t, card, image) ? (t.n || 0) + 1 : 1 };
}

// ---- the watch of a start: gpuWatch(w, st, now) → { w, verdict, why } ----
// st: lord.android.state()'s running, frozen, ready, render, systemUi (its process, 0 none); verdict: 'wait', 'ok', 'failed' (why 'gone', 'timeout', 'drops', 'ui', 'buffers') or
// 'other' (what runs isn't on the card asked for: another start's; nothing is concluded). card false: the start without
// the card that follows a failure, done as soon as its launcher is up
export const gpuWatchStart = (now, render = '', refused = 0) => ({ since: Number(now) || 0, render, refused: Number(refused) || 0, goneAt: 0, readyAt: 0, drops: 0, ui: 0, uiChanges: 0 });
// lord-server refused enough of Android's buffers since `from` of them, with Android on a card
export const gpuRefused = (st, from) => !!st && androidRenderOk(st.render) && (Number(st.refused) || 0) - (Number(from) || 0) >= GPU_REFUSED;
export function gpuWatch(w, st, now) {
  const s = { ...w }, a = st || {}, t = Number(now) || 0;
  const end = (verdict, why = '') => ({ w: s, verdict, why });
  if (!a.running) {
    if (!s.goneAt) s.goneAt = t;
    return t - s.goneAt >= GPU_GONE_MS ? end('failed', 'gone') : end('wait');
  }
  s.goneAt = 0;
  // the state file is written a moment after the service starts: only another node, or none once the launcher is up
  if (a.render ? a.render !== s.render : a.ready && s.render) return end('other');
  if (s.render && gpuRefused(a, s.refused)) return end('failed', 'buffers');
  // paused with its launcher up: it lived through its start, and nothing more can be seen of it now
  if (a.frozen) return end(a.ready ? 'ok' : 'wait');
  const ui = Number(a.systemUi) || 0;
  if (s.render && ui && ui !== s.ui) {
    if (s.ui) { s.uiChanges++; s.readyAt = 0; }
    s.ui = ui;
    if (s.uiChanges >= GPU_UI_CHANGES) return end('failed', 'ui');
    if (s.uiChanges && a.ready) s.readyAt = t;     // the quiet time counts from its last start
  }
  if (a.ready) {
    if (!s.render) return end('ok');
    if (!s.readyAt) s.readyAt = t;
    return t - s.readyAt >= GPU_SETTLE_MS ? end('ok') : end('wait');
  }
  if (s.readyAt) {
    s.readyAt = 0;
    s.drops++;
    s.since = t;                                 // its services start again: their own time to come up
    if (s.drops >= GPU_DROPS) return end('failed', 'drops');
  }
  return t - s.since >= GPU_READY_MS ? end('failed', 'timeout') : end('wait');
}

// Settings → Android → Graphics: what Android draws with now ('card', 'cpu', or '' while it is stopped), and the note
// under the choice: why the next start won't use the card although the person's choice is the card ('' none)
export const gpuInUse = (st) => (!st || !st.running ? '' : androidRenderOk(st.render) ? 'card' : 'cpu');
export const gpuNote = (plan) => (!plan || !plan.why || plan.why === 'choice' ? '' : plan.why);
// the choice (or a card tried again) waits for the next start: Android runs on the other one
export function gpuRestartNeeded(st, plan) {
  const now = gpuInUse(st);
  return !!now && !!plan && (now === 'card') !== !!plan.render;
}
