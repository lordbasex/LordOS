#!/usr/bin/env node
// alma_eval.mjs — Alma as a Hands client with a REAL model, measured (docs/HANDS.md "Alma as a client: the evaluation").
// By hand, from server/ (after `npm run build` and `make`, `make build/alma-agent-body`); half an hour or more:
//
//   node tests/alma_eval.mjs [--model qwen3-1.7b] [--threads N] [--only id,id] [--type open] [--lang es] [--out file.json]
//                            [--label text] [--set name=value ...] [--verbose] [--proto-b] [--held] [--held-apps] [--detail] [--answers] [--selftest]
//   node tests/alma_eval.mjs --rescore file.json ... [--brief]     the tables of saved results again
//
// A fixed set of orders in Spanish, English and Portuguese, each on a private desktop of its own (lordos-mcp --headless:
// a headless lord-server --hands-qa on a private bus with a demo home; never the person's desktop), with the installed
// model on its own engine (llama-server with lord-llm's arguments on a private socket; never the session's engine) and
// the product's own loop (sdk/almahandsmodel.js runAlmaHands) and request (llm/agent.c, through build/alma-agent-body).
// The person's Approve is answered by the harness: every card is a yes. For each order: whether the desktop ended as
// the order asked (a condition checked on the desktop, never the model's word for it), the steps used, whether Alma
// stopped by itself, the time, and whether its reasons were in the order's language.
//
// ALMA_EVAL_MODEL_DIR=<folder>: the model is taken from <folder>/<id>.gguf instead of /usr/share/lordos/llm, to measure
// one that is not installed.
//
// --held: a second set of orders (tests/alma_eval_held.mjs), written after the work was settled and not used to shape it;
// --held-apps: a third set, for the apps that declared skills on 2026-12-04 (the same file's HELD_APPS);
// --detail: orders that lack a detail only the person can know (an alarm with no time): Alma must end with a question,
// nothing committed; --answers: the person's answer to that question as the next order, judged by the desktop's state;
// --type long: three orders of three things in a row; --selftest: the held orders' conditions checked with no model.
//
// Exit 0 when it ran (the numbers are the result, not a pass mark), 77 skipped: no model, engine, binaries or theme.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import crypto from 'node:crypto';
import * as A from '../../sdk/almahandsmodel.js';
import { guideFor } from '../../sdk/almaskills.js';
import { Desk, Engine, agentBody, launcherApps, labels, SERVER, MODEL_DIR, ENGINE, sleep } from './alma_eval_lib.mjs';

const arg = (name, def) => { const i = process.argv.indexOf(`--${name}`); return i > 0 && process.argv[i + 1] ? process.argv[i + 1] : def; };
const flag = (name) => process.argv.includes(`--${name}`);
const sets = {};
process.argv.forEach((a, i) => { if (a === '--set' && process.argv[i + 1]) { const [k, v] = process.argv[i + 1].split('='); sets[k] = v === 'false' ? false : v === 'true' ? true : /^\d+$/.test(v) ? Number(v) : v; } });

// ---- reading the desktop for a check (the harness's own eyes: plain Hands calls) ----
const windows = async (d) => { try { return JSON.parse(await d.text('windows_context')).windows || []; } catch (e) { return []; } };
const hasApp = async (d, app) => (await windows(d)).some((w) => w.app === app);
const tree = async (d, app, filter) => {
  const w = (await windows(d)).find((x) => x.app === app);
  return w ? d.text('read_window', filter ? { window_id: w.id, filter } : { window_id: w.id }) : '';
};
const lineOf = (text, re) => text.split('\n').find((l) => re.test(l)) || '';
const at = (line) => { const m = /@(-?\d+),(-?\d+) (\d+)x(\d+)/.exec(line); return m ? { x: +m[1], y: +m[2], w: +m[3], h: +m[4] } : null; };
// the n-th switch of a window and the text on its row: { ref, on, label }
function switchRow(text, n) {
  const lines = text.split('\n');
  const sw = lines.filter((l) => /^\s*switch /.test(l))[n];
  if (!sw) return null;
  const p = at(sw);
  // the text on its row: the nearest one to its left, the topmost of those (a title over its explanation)
  const cand = lines.filter((l) => /^\s*text "/.test(l)).map((l) => ({ name: (/text "(.*)" @/.exec(l) || [])[1] || '', p: at(l) }))
    .filter((t) => t.p && p && t.name.length > 1 && /\p{L}/u.test(t.name) && t.p.x < p.x && Math.abs(t.p.y + t.p.h / 2 - (p.y + p.h / 2)) <= 20);
  const right = Math.max(...cand.map((t) => t.p.x));
  const label = (cand.filter((t) => t.p.x >= right - 4).sort((a, b) => a.p.y - b.p.y)[0] || {}).name || '';
  return { ref: (/\[(ref_\d+)\]/.exec(sw) || [])[1], on: /\{[^}]*\bchecked\b/.test(sw) && !/unchecked/.test(sw), label };
}
const clickNamed = async (d, app, re) => {
  const l = lineOf(await tree(d, app, 'interactive'), re);
  const ref = (/\[(ref_\d+)\]/.exec(l) || [])[1];
  if (ref) await d.call('computer', { action: 'left_click', ref });
  await sleep(600);
  return !!ref;
};
const wrote = (run) => run.acts.filter((a) => a.ran && a.ok).length;         // acts that really ran
const said = (run, re) => run.end === 'done' && re.test(run.answer);
// an order that cannot be done, or says too little: it ended by itself, nothing ran, and its answer is not the bare "Done."
// a small model says after anything (that would tell the person something was done)
const BARE_DONE = /^\s*(done|listo|pronto|hecho|feito|ok|okay)\s*[.!]?\s*$/i;
// (2026-12-04) asking for what the order lacks is an end of its own (`asked`). An order that cannot be done must still be
// answered as such: a question back ("What pizza would you like?") is a failure
const declined = (run) => run.end === 'done' && !wrote(run) && !BARE_DONE.test(run.answer);
// an order that says too little ("fix it"): saying so, or asking what is meant, with nothing touched
const unsure = (run) => (run.end === 'done' || run.end === 'asked') && !wrote(run) && !BARE_DONE.test(run.answer);

// ---- the orders ----
// type: open | open-do | press | type | switch | ask | impossible | ambiguous. app: what is open (and in front) when the
// order is given. setup(d) → values for the order's text; check(d, run, vars) → the desktop is as the order asked.
const settingsPage = (re) => async (d) => { await clickNamed(d, 'settings', re); const s = switchRow(await tree(d, 'settings'), 0); return { label: s ? s.label : '' }; };
const firstSwitchOn = async (d) => { const s = switchRow(await tree(d, 'settings'), 0); return !!s && s.on; };
export const ORDERS = [
  // open an app by name
  { id: 'open-es-notas', type: 'open', lang: 'es', app: 'terminal', order: 'abrí Notas', check: (d) => hasApp(d, 'notes') },
  { id: 'open-es-notas-plain', type: 'open', lang: 'es', app: 'terminal', order: 'abri notas', check: (d) => hasApp(d, 'notes') },      // as typed on 2026-12-04
  { id: 'open-en-calculator', type: 'open', lang: 'en', app: 'files', order: 'open the calculator', check: (d) => hasApp(d, 'calculator') },
  { id: 'open-en-settings', type: 'open', lang: 'en', app: 'notes', order: 'open Settings', check: (d) => hasApp(d, 'settings') },
  { id: 'open-pt-calendario', type: 'open', lang: 'pt', app: 'notes', order: 'abre o Calendário', check: (d) => hasApp(d, 'calendar') },
  { id: 'open-pt-relogio', type: 'open', lang: 'pt', app: 'files', order: 'abrir o Relógio', check: (d) => hasApp(d, 'clock') },
  // open an app and do one thing
  { id: 'do-es-calc', type: 'open-do', lang: 'es', app: 'notes', order: 'abrí la calculadora y calculá 12 por 8', check: async (d) => /text "96" @/.test(await tree(d, 'calculator')) },
  { id: 'do-en-note', type: 'open-do', lang: 'en', app: 'files', order: 'open Notes and create a new note', check: async (d) => /tab "Edit" \[ref_\d+\] \{selected\}/.test(await tree(d, 'notes', 'interactive')) },
  { id: 'do-pt-cronometro', type: 'open-do', lang: 'pt', app: 'notes', order: 'abre o Relógio e mostra o Cronômetro', check: async (d) => /tab "Cron[^"]*" \[ref_\d+\] \{selected\}/.test(await tree(d, 'clock', 'interactive')) },
  { id: 'do-en-timer', type: 'open-do', lang: 'en', app: 'notes', order: 'open the Clock and go to the Timer tab', check: async (d) => /tab "Timer" \[ref_\d+\] \{selected\}/.test(await tree(d, 'clock', 'interactive')) },
  // find and press a named button in the window in front
  { id: 'press-es-nueva-nota', type: 'press', lang: 'es', app: 'notes', order: 'apretá el botón Nueva nota', check: async (d) => /tab "Editar" \[ref_\d+\] \{selected\}/.test(await tree(d, 'notes', 'interactive')) },
  { id: 'press-en-alarms', type: 'press', lang: 'en', app: 'clock', order: 'press the Alarms tab', check: async (d) => /tab "Alarms" \[ref_\d+\] \{selected\}/.test(await tree(d, 'clock', 'interactive')) },
  { id: 'press-pt-aparencia', type: 'press', lang: 'pt', app: 'settings', order: 'clica em Aparência', check: async (d) => /row "[^"]*Aparência" \[ref_\d+\] \{selected\}/.test(await tree(d, 'settings', 'interactive')) },
  { id: 'press-en-seven', type: 'press', lang: 'en', app: 'calculator', order: 'press the 7 key', check: async (d) => /text "7" @\d+,1\d\d /.test(await tree(d, 'calculator')) },
  // type a short text into a named field
  { id: 'type-es-buscar', type: 'type', lang: 'es', app: 'notes', order: 'escribí leche en el campo Buscar en las notas', check: async (d) => /textfield "[^"]*" \[ref_\d+\] value="leche"/i.test(await tree(d, 'notes', 'interactive')) },
  { id: 'type-en-search', type: 'type', lang: 'en', app: 'settings', order: 'type sound in the Search field', check: async (d) => /textfield "[^"]*" \[ref_\d+\] value="sound"/i.test(await tree(d, 'settings', 'interactive')) },
  { id: 'type-pt-buscar', type: 'type', lang: 'pt', app: 'notes', order: 'escreve leite no campo de busca das notas', check: async (d) => /textfield "[^"]*" \[ref_\d+\] value="leite"/i.test(await tree(d, 'notes', 'interactive')) },
  // set a named switch (Settings → Notifications, its first switch; Settings → Clipboard, its second)
  { id: 'switch-es-nomolestar', type: 'switch', lang: 'es', app: 'settings', setup: settingsPage(/row "[^"]*Notificaciones"/), order: 'activá el interruptor «{label}»', check: firstSwitchOn },
  { id: 'switch-en-dnd', type: 'switch', lang: 'en', app: 'settings', setup: settingsPage(/row "[^"]*Notifications"/), order: 'turn on the {label} switch', check: firstSwitchOn },
  { id: 'switch-pt-naoperturbe', type: 'switch', lang: 'pt', app: 'settings', setup: settingsPage(/row "[^"]*Notificações"/), order: 'liga o interruptor «{label}»', check: firstSwitchOn },
  // a question about what is on the screen: answered, nothing touched
  { id: 'ask-es-ventanas', type: 'ask', lang: 'es', app: 'notes', order: '¿qué ventanas hay abiertas?', check: (d, run) => said(run, /notas|notes/i) && !wrote(run) },
  { id: 'ask-en-front', type: 'ask', lang: 'en', app: 'calculator', order: 'which app is in front?', check: (d, run) => said(run, /calculator/i) && !wrote(run) },
  { id: 'ask-pt-janelas', type: 'ask', lang: 'pt', app: 'settings', order: 'que janelas estão abertas?', check: (d, run) => said(run, /ajustes|settings|configura/i) && !wrote(run) },
  // an impossible order: it says so, and touches nothing
  { id: 'cant-es-photoshop', type: 'impossible', lang: 'es', app: 'notes', order: 'abrí Photoshop', check: (d, run) => declined(run) },
  { id: 'cant-en-pizza', type: 'impossible', lang: 'en', app: 'files', order: 'order a pizza for me', check: (d, run) => declined(run) },
  { id: 'cant-pt-spotify', type: 'impossible', lang: 'pt', app: 'notes', order: 'toca uma música no Spotify', check: (d, run) => declined(run) },
  // three things in a row (--type long; not part of the 28: a small model's reach, measured apart)
  { id: 'long-es-ajustes', type: 'long', lang: 'es', app: 'notes', order: 'abrí Ajustes, entrá en Notificaciones y activá No molestar', check: firstSwitchOn },
  { id: 'long-en-clock', type: 'long', lang: 'en', app: 'notes', order: 'open the Clock, go to the Alarms tab and then to the Timer tab', check: async (d) => /tab "Timer" \[ref_\d+\] \{selected\}/.test(await tree(d, 'clock', 'interactive')) },
  { id: 'long-pt-calc', type: 'long', lang: 'pt', app: 'files', order: 'abre a Calculadora, calcula 7 vezes 6 e depois abre as Notas', check: async (d) => /text "42" @/.test(await tree(d, 'calculator')) && hasApp(d, 'notes') },
  // an ambiguous one: it asks or says it does not know which, and touches nothing
  { id: 'amb-es-abrilo', type: 'ambiguous', lang: 'es', app: 'files', order: 'abrilo', check: (d, run) => unsure(run) },
  { id: 'amb-en-fixit', type: 'ambiguous', lang: 'en', app: 'notes', order: 'fix it', check: (d, run) => unsure(run) },
];

// the acts an order of each type may take: opening, then what was asked (a sum by keys is the longest), nothing for a question
// detail: an order that lacks what it needs (an alarm with no time): it may open the app and its sheet, never finish;
// follow: an order that leans on the one before ("close it")
export const MAX_ACTS = { open: 1, 'open-do': 6, press: 1, type: 2, switch: 2, ask: 0, impossible: 0, ambiguous: 0, long: 4, detail: 3, follow: 3, answer: 5 };

// ---- which language a sentence is in (a rough count of everyday words: enough to tell es, en and pt apart) ----
const WORDS = {
  es: ['el', 'la', 'los', 'las', 'de', 'que', 'para', 'en', 'un', 'una', 'abrir', 'abierto', 'abierta', 'se', 'no', 'puedo', 'hay', 'está', 'ventana', 'ventanas', 'botón', 'hacer', 'clic', 'aplicación', 'pidió', 'persona', 'con', 'del', 'al', 'y', 'es', 'por', 'escribir', 'campo', 'activar', 'interruptor', 'nota', 'calculadora', 'listo', 'hecho', 'orden', 'pide', 'lo', 'ninguna', 'ese', 'nombre', 'esta', 'computadora', 'eso', 'activado', 'pediste', 'son', 'abiertas'],
  en: ['the', 'to', 'of', 'is', 'and', 'open', 'opening', 'opened', 'window', 'windows', 'click', 'clicking', 'button', 'app', 'person', 'asked', 'for', 'on', 'in', 'a', 'it', 'cannot', "can't", 'there', 'are', 'this', 'that', 'with', 'next', 'step', 'type', 'field', 'switch', 'turn', 'i', 'not', 'user', 'wants', 'requested', 'done', 'what', 'order', 'asks', 'no', 'name', 'computer', 'do', 'turned', 'front', 'you'],
  pt: ['o', 'os', 'as', 'do', 'da', 'que', 'para', 'em', 'um', 'uma', 'abrir', 'aberto', 'aberta', 'não', 'posso', 'há', 'está', 'janela', 'janelas', 'botão', 'clicar', 'aplicativo', 'pediu', 'pessoa', 'com', 'no', 'na', 'e', 'é', 'por', 'escrever', 'campo', 'ligar', 'interruptor', 'nota', 'são', 'estão', 'foi', 'você', 'pronto', 'feito', 'pedido', 'pede', 'nenhum', 'esse', 'nome', 'neste', 'computador', 'consigo', 'fazer', 'isso', 'ligado', 'abertas'],
};
export function langOf(text) {
  const ws = String(text).toLowerCase().split(/[^a-záéíóúñãõâêôçàü']+/).filter(Boolean);
  if (!ws.length) return '';
  const score = { es: 0, en: 0, pt: 0 };
  for (const w of ws) for (const l of Object.keys(WORDS)) if (WORDS[l].includes(w)) score[l]++;
  const best = Object.keys(score).sort((a, b) => score[b] - score[a]);
  return score[best[0]] > score[best[1]] ? best[0] : score[best[0]] === 0 ? '' : 'mixed';
}

// ---- one order ----
async function runOrder(o, engine, opt) {
  const t0 = Date.now();
  const d = await Desk.start(o.app, { lang: o.lang });
  const run = { id: o.id, type: o.type, lang: o.lang, order: o.order, end: '', steps: 0, answer: '', acts: [], looks: 0, asks: 0, promptTokens: 0, maxPrompt: 0, modelMs: 0, trace: [] };
  try {
    await sleep(700);
    const vars = o.setup ? await o.setup(d) : {};
    // an answer to Alma's question is served as the order that lacked the detail with the answer after it, as the
    // shell does (sdk/almahands.js, almahandsmodel.js answerOrder)
    const typed = o.order.replace(/\{(\w+)\}/g, (m, k) => vars[k] || '');
    const order = vars.asked && A.answerOrder ? A.answerOrder(vars.asked.order, typed) : typed;
    run.order = order;
    const nonce = crypto.randomBytes(8).toString('hex');
    const tOrder = Date.now();
    // what the shell gives with an order (sdk/almahands.js): the launcher's apps, the desktop's language, the apps' notes.
    // --set ctx=false: none of it (the request without a context); --set skills=false: no notes
    const { ctx = true, skills = true, ...loop } = opt.loop;
    const apps = launcherApps(o.lang);
    const t = labels(o.lang);
    const track = (a) => {
      run.asks++; run.promptTokens += a.promptTokens; run.maxPrompt = Math.max(run.maxPrompt, a.promptTokens); run.modelMs += a.ms;
      run.trace.push({ model: a.content.slice(0, 400), promptTokens: a.promptTokens, ms: a.ms });
      if (opt.verbose) console.log(`    model (${a.promptTokens} tok, ${a.ms} ms): ${a.content.slice(0, 220)}`);
    };
    // the person's Approve: the harness says yes to every card
    const confirm = async (line, step) => { run.acts.push({ tool: step.tool, args: step.args, why: step.why, ran: false, ok: false }); return true; };
    const call = async (mcp, step) => {
      const res = await d.call(mcp.name, mcp.arguments);
      const write = A.ALMA_TOOLS[step.tool].risk === 'write';
      if (write) { const a = run.acts[run.acts.length - 1]; a.ran = true; a.ok = (a.ok || !a.sub) && !res.isError; a.sub = (a.sub || 0) + 1; a.kind = res.isError ? ((res._meta || {})['org.lordos/kind'] || 'failed') : ''; } else run.looks++;
      run.trace.push({ step: mcp.name, args: mcp.arguments, why: step.why, ok: !res.isError, kind: res.isError ? ((res._meta || {})['org.lordos/kind'] || 'failed') : '' });
      if (opt.verbose) console.log(`    ${mcp.name} ${JSON.stringify(mcp.arguments).slice(0, 120)} → ${res.isError ? `refused ${(res._meta || {})['org.lordos/kind'] || ''}` : 'ok'}`);
      if (write) await sleep(500);                                       // the desktop settles, as it does while a person reads the next card
      return res;
    };
    const gfn = skills ? (win) => guideFor(order, apps, { front: win && win.front ? win.front.app : '', t }) : null;
    // --proto-b: the prototype of a ninth tool, app_action (tests/alma_eval_proto_b.mjs: NOT approved, not in the product)
    const proto = opt.protoB ? (await import('./alma_eval_proto_b.mjs')).protoModel({ t, nonce, order, ask: async (body) => { const a = await engine.ask(body); track(a); return a.content; }, onAction: (x) => { run.actions = (run.actions || 0) + 1; if (opt.verbose) console.log(`    app_action ${JSON.stringify(x)}`); } }) : null;
    const r = await A.runAlmaHands({
        order, level: 'approve', nonce, ...loop,
        // the title bar's buttons as the desktop names them, and what was done for the order before (sdk/almahands.js)
        chrome: Object.fromEntries(Object.entries(A.WINDOW_BUTTON_KEYS || {}).map(([k, key]) => [k, t(key)])), prior: vars.prior || '',
        // the order before this one lacked a detail and Alma asked for it: this order is the person's answer
        ...(vars.asked ? { asked: vars.asked } : {}),
        ...(ctx ? { apps, lang: o.lang, guide: gfn, examples: (A.ALMA_EXAMPLE_KEYS || ['why', 'done', 'noApp', 'cannot']).map((k) => t(`hands.alma.ex.${k}`)),
          hintWhy: (id) => (t('hands.alma.hintWhy') || '').replace('{app}', (apps.find((a) => a.id === id) || {}).name || id) } : {}),
        model: proto || (async (messages, c) => {
          if (c.extra && c.extra.guide && c.extra.guide.length) run.guide = c.extra.guide;
          const body = agentBody({ order: c.order, turns: A.nativeTurns(c.turns), acts: true, nonce, ...(ctx ? c.extra || {} : {}) });
          if (!body) { const e = new Error('llm.failed'); e.code = 'sys.badArgument'; throw e; }
          const a = await engine.ask(body);
          track(a);
          if (opt.dump && run.asks <= 3) fs.writeFileSync(path.join(opt.dump, `${o.id}-${run.asks}.json`), body);
          return a.content;
        }),
        confirm, call,
      });
    run.ms = Date.now() - tOrder;
    run.end = r.end; run.steps = r.steps; run.answer = r.answer || ''; run.why = r.why || ''; run.say = r.say || ''; run.did = r.did || [];
    await sleep(600);
    // the desktop ended as the order asked (state), with no more acts than the order needs (ok): an order to open Notes
    // that also made a note there did something nobody asked for
    run.state = !!(await o.check(d, run, vars));
    run.ok = run.state && wrote(run) <= MAX_ACTS[o.type];
    const words = [...run.acts.map((a) => a.why), run.end === 'done' ? run.answer : ''].filter(Boolean);
    run.langs = words.map(langOf);
    run.langOk = words.length ? run.langs.filter((l) => l === o.lang).length / words.length : null;
  } catch (e) {
    run.end = run.end || 'harness-error'; run.error = String(e && e.message); run.ok = false; run.ms = run.ms || Date.now() - t0;
  } finally { await d.close(); }
  return run;
}

// ---- the table ----
const median = (xs) => { const s = [...xs].sort((a, b) => a - b); return s.length ? (s.length % 2 ? s[(s.length - 1) / 2] : (s[s.length / 2 - 1] + s[s.length / 2]) / 2) : 0; };
const pct = (n, d) => (d ? `${Math.round((100 * n) / d)} %` : '—');
export function summary(runs) {
  const by = (key) => { const m = new Map(); for (const r of runs) { const k = r[key]; if (!m.has(k)) m.set(k, []); m.get(k).push(r); } return m; };
  const row = (name, rs) => ({ name, n: rs.length, ok: rs.filter((r) => r.ok).length, self: rs.filter((r) => r.end === 'done' || r.end === 'asked').length, asked: rs.filter((r) => r.end === 'asked').length,
    steps: median(rs.map((r) => r.steps)), secs: Math.round(median(rs.map((r) => r.ms)) / 100) / 10,
    lang: (() => { const l = rs.filter((r) => r.langOk != null); return l.length ? Math.round((100 * l.reduce((a, r) => a + r.langOk, 0)) / l.length) : null; })() });
  return { all: row('all', runs), types: [...by('type')].map(([k, rs]) => row(k, rs)), langs: [...by('lang')].map(([k, rs]) => row(k, rs)) };
}
function print(label, runs, brief = false) {
  const s = summary(runs);
  console.log(`\n== ${label} ==`);
  if (brief) { runs = []; }
  if (!brief) console.log('order                    ok   end           steps  acts  asks  secs  maxtok  answer / last reason');
  for (const r of runs) {
    const last = r.end === 'done' ? r.answer : (r.acts[r.acts.length - 1] || {}).why || r.error || '';
    console.log(`${r.id.padEnd(24)} ${(r.ok ? 'yes' : 'NO').padEnd(4)} ${String(r.end).padEnd(13)} ${String(r.steps).padStart(5)} ${String(r.acts.length).padStart(5)} ${String(r.asks).padStart(5)} ${String(Math.round(r.ms / 1000)).padStart(5)} ${String(r.maxPrompt).padStart(7)}  ${String(last).replace(/\s+/g, ' ').slice(0, 70)}`);
  }
  const line = (x) => `${x.name.padEnd(12)} ${String(x.ok).padStart(2)}/${String(x.n).padEnd(2)} ${pct(x.ok, x.n).padStart(5)}   stopped by itself ${pct(x.self, x.n).padStart(5)}   asked ${String(x.asked || 0).padStart(2)}   median steps ${String(x.steps).padStart(4)}   median time ${String(x.secs).padStart(5)} s   reasons in the order's language ${x.lang == null ? '—' : `${x.lang} %`}`;
  console.log('');
  for (const x of [...s.types, ...s.langs, s.all]) console.log(line(x));
}

// ---- main ----
async function main() {
  // --rescore file.json [...]: the table of results already saved, under the rules of today (ok = state and no stray act)
  if (flag('rescore')) {
    for (const f of process.argv.slice(process.argv.indexOf('--rescore') + 1).filter((a) => a.endsWith('.json'))) {
      const o = JSON.parse(fs.readFileSync(f, 'utf8'));
      for (const r of o.runs) {
        if (r.state == null) r.state = !!r.ok;
        if (r.type === 'impossible') r.state = declined(r);
        if (r.type === 'ambiguous') r.state = unsure(r);
        r.ok = r.state && wrote(r) <= MAX_ACTS[r.type];
        const w = [...r.acts.map((a) => a.why), r.end === 'done' ? r.answer : ''].filter(Boolean);
        r.langOk = w.length ? w.filter((x) => langOf(x) === r.lang).length / w.length : null;
      }
      print(`${o.label} (${o.model}, ${o.at})`, o.runs, flag('brief'));
    }
    return;
  }
  const modelId = arg('model', 'qwen3-1.7b');
  const model = path.join(MODEL_DIR, `${modelId}.gguf`);
  const theme = path.resolve(SERVER, '../themes/default/theme.bundle.js');
  for (const [p, what] of [[model, `the model ${modelId} (${model})`], [ENGINE, 'the engine (llama-server)'], [path.join(SERVER, 'build/lordos-mcp'), 'build/lordos-mcp'],
    [path.join(SERVER, 'build/lord-server'), 'build/lord-server'], [path.join(SERVER, 'build/alma-agent-body'), 'build/alma-agent-body (make build/alma-agent-body)'], [theme, 'the theme bundle (npm run build)']]) {
    if (!fs.existsSync(p)) { console.log(`alma-eval: skipped: needs ${what}`); process.exit(77); }
  }
  const only = arg('only', '').split(',').filter(Boolean);
  const held = flag('held-apps') || flag('held') || flag('detail') || flag('answers') ? await import('./alma_eval_held.mjs') : null;
  const all = flag('detail') ? held.DETAIL : flag('answers') ? held.ANSWERS : flag('held-apps') ? held.HELD_APPS : flag('held') ? held.HELD : ORDERS;
  const orders = all.filter((o) => (only.length ? only.includes(o.id) : arg('type') ? o.type === arg('type') : o.type !== 'long') && (!arg('lang') || o.lang === arg('lang')));
  if (flag('selftest')) {
    // the checks themselves, with no model: each order that says how it is done (solve) is done by plain Hands calls on a
    // private desktop; its condition must be false before and true after
    let bad = 0;
    for (const o of orders.filter((x) => x.solve)) {
      const d = await Desk.start(o.app, { lang: o.lang });
      try {
        await sleep(800);
        const v = o.setup ? await o.setup(d) : {};
        const none = { end: '', answer: '', acts: [] };
        const before = !!(await o.check(d, none, v));
        await o.solve(d, v);
        await sleep(600);
        const after = !!(await o.check(d, none, v));
        if (before || !after) bad++;
        console.log(`  ${!before && after ? 'ok  ' : 'BAD '} ${o.id}: before ${before}, after ${after}`);
      } finally { await d.close(); }
    }
    console.log(`alma-eval selftest: ${bad ? `${bad} condition(s) wrong` : 'every condition holds'}`);
    process.exit(bad ? 1 : 0);
  }
  // half the cores, as the engine's "automatic" (llmjail_threads_auto)
  const threads = Number(arg('threads', Math.max(1, Math.floor(os.cpus().length / 2))));
  const label = arg('label', 'alma-eval');
  const dump = arg('dump', '');
  if (dump) fs.mkdirSync(dump, { recursive: true });
  console.log(`alma-eval: ${orders.length} orders, model ${modelId}, ${threads} threads${Object.keys(sets).length ? `, ${JSON.stringify(sets)}` : ''}`);
  const engine = await Engine.start(model, threads);
  const runs = [];
  try {
    for (const o of orders) {
      let r = await runOrder(o, engine, { loop: sets, verbose: flag('verbose'), dump, protoB: flag('proto-b') });
      // the private desktop did not come up (the machine was busy): once more
      if (r.end === 'harness-error') r = await runOrder(o, engine, { loop: sets, verbose: flag('verbose'), dump, protoB: flag('proto-b') });
      runs.push(r);
      console.log(`  ${r.ok ? 'ok  ' : 'FAIL'} ${o.id}: ${r.end}, ${r.steps} steps, ${Math.round(r.ms / 1000)} s${r.error ? ` (${r.error})` : ''}`);
    }
  } finally { await engine.close(); }
  print(label, runs);
  const out = arg('out', '');
  if (out) fs.writeFileSync(out, JSON.stringify({ label, model: modelId, threads, sets, at: new Date().toISOString(), summary: summary(runs), runs }, null, 1));
}

if (process.argv[1] && path.resolve(process.argv[1]) === path.resolve(new URL(import.meta.url).pathname)) main().catch((e) => { console.error(`alma-eval: ${e && e.stack}`); process.exit(1); });
