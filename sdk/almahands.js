// almahands.js — Alma as a Hands client, the shell's side (docs/HANDS.md "Alma as a client"; approved by the maintainer
// on 2026-12-03). The desktop's own context only: lord.hands is in no community theme's `lord` and no isolated app's.
//
// The loop is sdk/almahandsmodel.js runAlmaHands (pure: the strict reader of the model's answer, the bounds). This file
// gives it the three things it asks for, through lord-server and nothing else:
//   model    lord.hands.almaAsk(model, order, turns) → a job; its answer is taken with lord.sentinela.take
//   call     lord.hands.almaStep(tool, args, why) → queued by lord-server, answered in lord.hands.status().alma.result
//   confirm  the same almaStep first: for a write step lord-server only looks, says `approval` and gives the card
//            (status().alma.card: what it would really act on). The person's press on the card's Approve is
//            lord.hands.almaApprove(card.id, true), made in that press's own handler; Skip is almaApprove(id, false).
// lord-server decides everything: this file can ask, never run. A step it never approved is refused there.
//
// Every native call is made inside the callback of ONE interval, started in the handler of the person's own press on
// Send: such a callback keeps the origin of the run that set it (the shell's, the person's input; js.c run_origin),
// whatever else ran in the same tick. A promise's continuation has no such guarantee, so the loop's awaits only leave
// a request here (`op`) and the interval carries it out.
import { createStore } from './store.js';
import { runAlmaHands, nativeTurns, nativeResult, cardView, almaLevel, answerOrder, ALMA_TOOLS, ALMA_ORDER_MAX, ALMA_STEPS_DEFAULT, ALMA_EXAMPLE_KEYS, WINDOW_BUTTON_KEYS } from './almahandsmodel.js';
import { guideFor, appWords, declaredSkills } from './almaskills.js';
import { llmHandsSmall } from './llmcatalog.js';
import { listApps, getApp } from './windows.js';
import { t, appName, locale } from './i18n.js';
import { handsStatus, refreshHands } from './hands.jsx';
import { pausedNotice } from './handsmodel.js';
import { clearTextFocus } from './components.jsx';
import { settings } from './settings.js';

const api = () => (typeof lord !== 'undefined' && lord.hands && typeof lord.hands.almaStep === 'function' ? lord.hands : null);
const llm = () => (typeof lord !== 'undefined' && lord.sentinela && typeof lord.sentinela.take === 'function' ? lord.sentinela : null);

// what the panel shows: open; running (an order is being served); order; lines (the steps as they happen: panelLine);
// card (cardView of lord-server's card, null none) with n its step; thinking (the model is being asked); end
// ({ end, steps, answer } of the loop, null while it runs or before any); max the step bound; reply: the last order
// ended with Alma's question (end 'asked') and what the person sends next is their answer to it
export const almaHands = createStore({ open: false, running: false, order: '', lines: [], card: null, thinking: false, end: null, reply: false, max: ALMA_STEPS_DEFAULT });
const patch = (p) => almaHands.set((s) => ({ ...s, ...p }));

export function openAlmaPanel() { refreshHands(); patch({ open: true }); }
export function closeAlmaPanel() { if (almaHands.get().running) stopAlma(); before = null; patch({ open: false, reply: false }); }
// What was done for the order before this one, while the panel stays open (the loop's own facts: its end's `did`), for
// ten minutes: "close it", "write hello there" lean on it (almahandsmodel.js priorLine). Closing the panel forgets it.
// asked: that order lacked a detail and ended with Alma's question ({ order, question }): the next thing the person
// sends is their answer, served as that order with the answer after it (answerOrder), the question beside the first
// look. Once: an answer is never answered with a second question, and "New order" in the panel drops it.
let before = null;
export function forgetAlmaQuestion() { if (before) before.asked = null; patch({ reply: false }); }
const PRIOR_MS = 600000;

// the installed model Alma's functions use (Sentinela's chosen one when it is installed, else the first installed), or ''
export function almaHandsModel() {
  const a = llm();
  if (!a) return '';
  let ok = false, models = [];
  try { ok = !!a.available(); models = a.models() || []; } catch (e) { return ''; }
  if (!ok || !models.length) return '';
  const chosen = (settings.get().sentinela || {}).model;
  return models.some((m) => m.id === chosen) ? chosen : String(models[0].id || '');
}

// Is the installed model below what this mode needs (sdk/llmcatalog.js `hands`)? Measured with tests/alma_eval.mjs
// (docs/HANDS.md "The evaluation"): the panel says so before an order, rather than letting the person watch it fail.
// → null (never with the recommended model), or { model: its name, better: the model recommended for acting, have:
// that one is installed already, only not the one in use }
export function almaModelSmall() {
  const a = llm();
  let have = [];
  try { have = a ? (a.models() || []).map((m) => String(m.id || '')) : []; } catch (e) { have = []; }
  return llmHandsSmall(almaHandsModel(), have);
}

const TICK_MS = 60, MODEL_MAX_MS = 320000, STEP_MAX_MS = 150000;
let timer = null, op = null, stop = false, asked = null;

function finish(value) { const o = op; op = null; if (o) o.resolve(value); }
function fail(err) { const o = op; op = null; if (o) o.reject(err); }

// one tick of the interval: the request the loop left is carried out, natives and all, here
function tick() {
  const a = api();
  if (!op) return;
  if (!a) { fail(new Error('gone')); return; }
  if (stop) { if (op.kind === 'ask') fail(new Error('stopped')); else finish({ ok: false, kind: 'stopped' }); return; }
  const now = Date.now();
  try {
    if (op.kind === 'ask') {
      if (!op.job) {
        const r = a.almaAsk(op.model, op.order, op.turns, op.extra);
        // refused: lord-server's closed word (Hands held, off, Alma's switch off…), or the engine's code (llm.busy): the
        // loop ends with that reason (almahandsmodel.js askEnd), never as an answer the model failed to give
        if (!r || r.ok !== true) { op.refused = (r && (r.error || r.kind)) || 'failed'; fail(new Error(op.refused)); return; }
        op.job = r.id;
        op.until = now + MODEL_MAX_MS;
        return;
      }
      const res = llm().take(op.job);
      if (res) { if (res.ok && typeof res.content === 'string') finish(res.content); else fail(new Error(res.error || 'llm.failed')); } else if (now > op.until) fail(new Error('llm.timeout'));
      return;
    }
    if (!op.id) {
      // a look the loop makes before the model was asked anything (the windows, the window in front) carries the order's
      // text: lord-server opens the order with it, under the same conditions as almaAsk (the person's own fresh press)
      const r = op.open ? a.almaStep(op.step.tool, op.step.args, op.step.why || '', op.open) : a.almaStep(op.step.tool, op.step.args, op.step.why || '');
      if (!r || r.ok !== true) { finish({ ok: false, kind: (r && r.kind) || 'failed' }); return; }
      op.id = r.id;
      op.until = now + STEP_MAX_MS;
      return;
    }
    const st = a.status();
    const res = st && st.alma && st.alma.result;
    if (res && res.id === op.id) finish({ ok: res.ok === true, kind: res.kind || '', out: res.out || '', card: cardView(st.alma.card) });
    else if (!st || !st.alma || !st.alma.order) finish({ ok: false, kind: st && st.hold ? 'stopped' : 'off' });
    else if (now > op.until) finish({ ok: false, kind: 'failed' });
  } catch (e) {
    // lord-server refused the call itself (an agent's input came in between): the step is not run
    if (op && op.kind === 'ask') fail(e); else finish({ ok: false, kind: 'person-only' });
  }
}
const request = (o) => new Promise((resolve, reject) => { op = { ...o, resolve, reject }; });

// The person's own press on Send (call it only from that handler): one order, served until the loop ends.
export function startAlmaOrder(text) {
  const a = api();
  const typed = String(text || '').trim().slice(0, ALMA_ORDER_MAX);
  // the answer to Alma's question: the order it asked about, with the answer (both the person's own words)
  const link = typed && before && before.asked && Date.now() - before.at < PRIOR_MS ? before.asked : null;
  const order = link ? answerOrder(link.order, typed) : typed;
  const st = handsStatus.get();
  const model = almaHandsModel();
  if (!a || !order || almaHands.get().running || !st.alma || !st.alma.use) return false;
  // Hands is paused (the person's Stop) or off: no order is taken at all, nothing is asked of lord-server or the model.
  // The panel says so with the way back (Resume) and keeps what was typed.
  if (pausedNotice(st) || st.hold === true || !st.on) return false;
  if (!model) { patch({ end: { end: 'no-model', steps: 0, answer: '' }, order: typed, lines: [], card: null }); return false; }
  clearTextFocus();                     // the keys leave the panel's own field: what Alma types never lands here
  stop = false;
  op = null;
  if (before) before.asked = null;      // a question is answered once
  patch({ running: true, order: typed, lines: [], card: null, thinking: false, end: null, reply: false });
  if (timer) clearInterval(timer);
  timer = setInterval(tick, TICK_MS);
  let asked0 = false;                   // the model was asked: the order is open in lord-server
  const level = almaLevel(st.alma.level);
  // (a later state of a step keeps the name the card gave it)
  const lineOf = (line) => almaHands.set((s) => { const was = s.lines.find((l) => l.n === line.n); return { ...s, lines: [...s.lines.filter((l) => l.n !== line.n), was && was.tool === line.tool && !line.name ? { ...line, name: was.name, role: was.role } : line] }; });
  // what goes with the order (lord.hands.almaAsk's context; lord-server checks each again): the apps the launcher lists
  // by id and name, the desktop's language, and the notes of the apps this order may need (their declared skills)
  const apps = listApps().map((x) => ({ id: x.id, name: appName(x), skills: declaredSkills(x) })).map((x) => ({ ...x, words: appWords(x) }));
  const prior = before && Date.now() - before.at < PRIOR_MS ? before.did : '';
  runAlmaHands({
    order, level,
    apps, lang: locale.get().lang,
    // the title bar's buttons as this desktop names them (offered only when the order asks to close, minimize or
    // maximize), and what was done for the order before
    chrome: Object.fromEntries(Object.entries(WINDOW_BUTTON_KEYS).map(([k, key]) => [k, t(key)])), prior, asked: link,
    guide: (win) => guideFor(order, apps, { front: win && win.front ? win.front.app : '', t: (key) => t(key) }),
    examples: ALMA_EXAMPLE_KEYS.map((k) => t(`hands.alma.ex.${k}`)),
    hintWhy: (id) => t('hands.alma.hintWhy', { app: appName(getApp(id)) || id }),
    stopped: () => stop,
    onStep: lineOf,
    model: async (messages, ctx) => {
      asked0 = true;
      patch({ thinking: true });
      try { return await request({ kind: 'ask', model, order, turns: nativeTurns(ctx.turns), extra: ctx.extra }); } finally { patch({ thinking: false }); }
    },
    call: async (mcp, step) => {
      const first = !asked0 && ALMA_TOOLS[step.tool].risk === 'read';
      return nativeResult(await request({ kind: 'step', step, open: first ? order : '' }));
    },
    // a write step: lord-server looks first and gives the card; only the person's press on it goes on
    confirm: async (line, step) => {
      const r = await request({ kind: 'step', step });
      if (r.ok || r.kind !== 'approval' || !r.card) return { refused: r.ok ? 'failed' : r.kind };
      const yes = await new Promise((resolve) => {
        asked = { id: r.card.id, resolve, until: Date.now() + Math.max(5, r.card.left || 120) * 1000 };
        patch({ card: { ...r.card, n: line.n } });
        // the row says what lord-server itself read of the target, as the card does
        lineOf({ ...line, name: r.card.name || line.name, role: r.card.role || line.role });
      });
      asked = null;
      patch({ card: null });
      return yes === true;
    },
  }).then((end) => {
    const ask = end && end.end === 'asked' && end.answer ? { order, question: end.answer } : null;
    if (end && ((Array.isArray(end.did) && end.did.length) || ask)) before = { did: Array.isArray(end.did) ? end.did : [], at: Date.now(), asked: ask };
    if (timer) { clearInterval(timer); timer = null; }
    op = null;
    patch({ running: false, thinking: false, card: null, end, reply: !!ask });
    refreshHands();
  });
  return true;
}

// The person's own press on the card (call it only from that handler): Approve marks the step in lord-server, which
// refuses the mark unless their real click or key came last; Skip drops the card there.
export function answerAlmaCard(yes) {
  const a = api(), q = asked;
  if (!q) return;
  let ok = false;
  try { ok = !!a && a.almaApprove(q.id, !!yes) === true; } catch (e) { ok = false; }
  q.resolve(!!yes && ok);
}

// Stop: Hands' own (lord.hands.stop: every agent stopped, held until the person turns Hands back on)
export function stopAlma() {
  stop = true;
  if (asked) asked.resolve(false);
  const a = api();
  if (a && typeof a.stop === 'function') { try { a.stop(); } catch (e) { /* gone */ } }
  refreshHands();
}

// Hands stopped from elsewhere (the banner, the panic key, a lock), the switch turned off, a card that ran out
let qaOpened = false;
handsStatus.subscribe(() => {
  const s = almaHands.get(), st = handsStatus.get();
  // the private QA desktop with Alma let in (lord-server --hands-qa, LORD_HANDS_QA_ALMA=1; tests/hands_e2e.py 19): the
  // panel is open from the start, as nobody is there to open it from Settings
  if (st.qa && st.alma && st.alma.use && !qaOpened) { qaOpened = true; patch({ open: true }); return; }
  if (!s.running) { if (s.open && st.alma && !st.alma.use && !st.qa) patch({ open: false }); return; }
  if (st.hold || !st.on || !st.alma || !st.alma.use) { stop = true; if (asked) asked.resolve(false); return; }
  if (asked && Date.now() > asked.until) asked.resolve(false);
});
