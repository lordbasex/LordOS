// alma_eval_proto_b.mjs — PROTOTYPE, NOT APPROVED, NOT IN THE PRODUCT. Only tests/alma_eval.mjs --proto-b loads it.
//
// The question it answers with numbers (docs/HANDS.md "App skills", option B): how much better does a small local model
// do when, besides Alma's eight tools, it may ask an app for one of the app's own declared actions,
//
//     {"tool":"app_action","app":"calculator","action":"compute","args":{"expression":"12*8"},"why":"…"}
//
// A ninth tool is a new tool word and a new way to act: a change to AGENTS.md "Alma as a Hands client" that the
// maintainer has not approved. So nothing here is wired into lord-server, the shell or the SDK. The harness plays both
// sides: it offers the tool to the model (its own request, built from the product's text plus the tool and the actions
// of the apps the order may need) and "runs" an action by making, through the same private desktop's Hands calls, the
// very steps the action's menu item or button would take (open the app, press the control by the name the app draws it
// with, set a field, type). In the product an action would instead be run by the app itself, through the path its menu
// item uses, after a card that names the app, the action and the arguments; see the report for that design.
//
// An action here: { id, does, args: { name: { type: 'line' | 'expr' | 'choice', of: [locale keys] } }, run: [steps] }
// with steps { press: 'locale.key' | '{arg}' } (a choice's value is a locale key), { set: 'locale.key', value: '{arg}' },
// { type: '{arg}=' }, { switch: '{arg}', value: '{arg}' }. Arguments are checked against their declared type before
// anything runs: a choice is one of its list, an expression is digits and operators, a line is one clean line.
import * as A from '../../sdk/almahandsmodel.js';

export const ACTIONS = {
  notes: [
    { id: 'new-note', does: 'make a new, empty note', args: {}, run: [{ press: 'notes.new' }] },
    { id: 'search', does: 'search the notes for some words', args: { text: { type: 'line' } }, run: [{ set: 'notes.search', value: '{text}' }] },
  ],
  calculator: [
    { id: 'compute', does: 'calculate an expression written with digits and + - * / ( )', args: { expression: { type: 'expr' } }, run: [{ type: '{expression}=' }] },
    { id: 'key', does: 'press one key of the calculator', args: { key: { type: 'key' } }, run: [{ pressName: '{key}' }] },
  ],
  clock: [
    { id: 'show', does: 'show one of its tabs', args: { tab: { type: 'choice', of: ['clock.tab.world', 'clock.tab.alarms', 'clock.tab.timer', 'clock.tab.stopwatch'] } }, run: [{ press: '{tab}' }] },
  ],
  settings: [
    { id: 'open-page', does: 'show one of its pages', args: { page: { type: 'choice', of: ['settings.section.general', 'settings.section.appearance', 'settings.section.wallpaper', 'settings.section.displays', 'settings.section.sound', 'settings.section.notifications'] } }, run: [{ press: '{page}' }] },
    { id: 'set-switch', does: 'turn a switch of the page shown on or off, by the name on its row', args: { name: { type: 'line' }, on: { type: 'choice', of: ['true', 'false'], plain: true } }, run: [{ switch: '{name}', value: '{on}' }] },
    { id: 'search', does: 'search the settings for some words', args: { text: { type: 'line' } }, run: [{ set: 'settings.search', value: '{text}' }] },
  ],
  calendar: [
    { id: 'view', does: 'show the day, the week or the month, or go to today', args: { view: { type: 'choice', of: ['calendar.view.day', 'calendar.view.week', 'calendar.view.month', 'calendar.today'] } }, run: [{ press: '{view}' }] },
    { id: 'new-event', does: 'start a new event for the person to fill in', args: {}, run: [{ press: 'calendar.newEvent' }] },
  ],
  files: [
    { id: 'open-place', does: 'show one of its places', args: { place: { type: 'choice', of: ['files.place.home', 'files.place.documents', 'files.place.downloads', 'files.place.trash'] } }, run: [{ press: '{place}' }] },
  ],
};

const EXPR = /^[0-9+\-*/().,% ]{1,40}$/;
const KEY = /^[0-9+\-*/().,%=C]$/;
const lineOk = (s) => typeof s === 'string' && s.length > 0 && s.length <= 80 && !/[\u0000-\u001f\u007f]/.test(s) && s.trim() === s;
// the model's arguments against the action's declared ones → the values the steps use (a choice as its label), or null
export function checkArgs(action, args, t) {
  if (!args || typeof args !== 'object' || Array.isArray(args)) return null;
  const out = {};
  for (const k of Object.keys(args)) if (!Object.prototype.hasOwnProperty.call(action.args, k)) return null;
  for (const [k, spec] of Object.entries(action.args)) {
    const v = args[k];
    if (typeof v !== 'string') return null;
    if (spec.type === 'choice') {
      const labels = spec.of.map((key) => (spec.plain ? key : t(key)));
      if (!labels.includes(v)) return null;
      out[k] = v;
    } else if (spec.type === 'expr') { if (!EXPR.test(v)) return null; out[k] = v; } else if (spec.type === 'key') { if (!KEY.test(v)) return null; out[k] = v; } else { if (!lineOk(v)) return null; out[k] = v; }
  }
  return out;
}

// the answer's schema: the product's tools, and one object per action offered (its app and id as constants, its
// arguments by their declared types: a choice is an enum of the labels the app draws)
function schemaFor(offered, apps, refs, t, looked) {
  const obj = (props, req) => ({ type: 'object', properties: props, required: req, additionalProperties: false });
  const why = { type: 'string', minLength: 1, maxLength: 200 }, line = { type: 'string', minLength: 1, maxLength: 160 }, win = { type: 'string', maxLength: 128 };
  const any = [obj({ tool: { const: 'find' }, window: win, query: line }, ['tool', 'window', 'query'])];
  if (!looked) any.push(obj({ tool: { const: 'windows' } }, ['tool']), obj({ tool: { const: 'read_window' }, window: win }, ['tool', 'window']), obj({ tool: { const: 'events' } }, ['tool']));
  if (refs.length) {
    any.push(obj({ tool: { const: 'click' }, ref: { enum: refs }, why }, ['tool', 'ref', 'why']));
    any.push(obj({ tool: { const: 'set_value' }, ref: { enum: refs }, value: line, why }, ['tool', 'ref', 'value', 'why']));
  }
  any.push(obj({ tool: { const: 'type' }, text: line, why }, ['tool', 'text', 'why']));
  any.push(obj({ tool: { const: 'open_app' }, app: { enum: apps.map((a) => a.id) }, why }, ['tool', 'app', 'why']));
  for (const { app, action } of offered) {
    const props = {}, req = [];
    for (const [k, spec] of Object.entries(action.args)) {
      props[k] = spec.type === 'choice' ? { enum: spec.of.map((key) => (spec.plain ? key : t(key))) } : spec.type === 'expr' ? { type: 'string', pattern: '^[0-9+*/().,% -]{1,40}$' } : spec.type === 'key' ? { type: 'string', pattern: '^[0-9+*/().,%=C-]$' } : { type: 'string', minLength: 1, maxLength: 80 };
      req.push(k);
    }
    any.push(obj({ tool: { const: 'app_action' }, app: { const: app }, action: { const: action.id }, args: obj(props, req), why }, ['tool', 'app', 'action', 'args', 'why']));
  }
  any.push(obj({ tool: { const: 'done' }, answer: { type: 'string', maxLength: 1000 } }, ['tool', 'answer']));
  return { anyOf: any };
}

// which actions go with an order: those of the apps whose skills the product's retrieval picks (sdk/almaskills.js
// guideFor gives lines "app: …"), and of the app in front
function offeredFor(guide, front) {
  const ids = new Set(guide.map((l) => l.split(':')[0]));
  if (front && ACTIONS[front]) ids.add(front);
  const out = [];
  for (const app of ids) for (const action of ACTIONS[app] || []) out.push({ app, action });
  return out.slice(0, 8);
}
const actionLine = ({ app, action }, t) => {
  const args = Object.entries(action.args).map(([k, s]) => `"${k}": ${s.type === 'choice' ? `one of ${s.of.map((key) => `"${s.plain ? key : t(key)}"`).join(', ')}` : s.type === 'expr' ? 'the expression, like "12*8"' : s.type === 'key' ? 'the key, like "7"' : 'the text'}`).join(', ');
  return `- {"tool":"app_action","app":"${app}","action":"${action.id}","args":{${args}},"why":"<reason>"} ${action.does}`;
};

// The prototype's loop: the product's flow (the windows and the window in front first, the window again after each
// act, the same strict reader for the eight tools, every act through `confirm`), plus app_action.
// engineAsk(body) → the model's text; call(mcp) → an MCP result; t(key) → the app's label
export async function runProtoB({ order, model, call, confirm, nonce, apps, lang, guide, t, maxSteps = 12 }) {
  const appList = A.almaApps(apps);
  const turns = [], refs = new Map();
  let steps = 0, bad = 0, refused = 0, front = '', fresh = false, last = '', same = 0;
  const end = (why, answer = '') => ({ end: why, steps, answer });
  const res = async (name, args) => A.resultOf(await call({ name, arguments: args }, { tool: name === 'windows_context' || name === 'read_window' || name === 'find' ? 'windows' : 'click', args: {} }));
  const readFront = async () => { steps++; const r = await res('read_window', { window_id: '' }); if (!r.ok) return ''; const v = A.compactTree(r.text); for (const [k, i] of v.refs) refs.set(k, i); return v.text; };
  const windows = async () => { steps++; const r = await res('windows_context', {}); const w = A.compactWindows(r.text); front = w.front ? w.front.app : ''; return w; };
  const w0 = await windows();
  const notes = typeof guide === 'function' ? guide(w0) : [];
  turns.push({ said: '{"tool":"windows"}', data: w0.text });
  const hint = A.openHint(order, appList);
  if (hint && hint.missing) turns[0].data += `\nNo app of this computer is called "${hint.missing}".`;
  if (w0.front) { turns.push({ said: '{"tool":"read_window","window":""}', data: await readFront() }); fresh = true; }
  const refOf = (name, roles) => { const f = A.foldText(name); for (const [k, i] of refs) if (A.foldText(i.name) === f && (!roles || roles.includes(i.role))) return k; return ''; };
  for (;;) {
    if (steps >= maxSteps) return end('step-limit');
    const offered = offeredFor(notes, front);
    const ctx = { lang, apps: appList, guide: [], fresh };
    const msgs = A.messagesFor(order, turns, nonce, 'approve', ctx);
    if (offered.length) msgs[0].content += `\nAn app can also be asked to do one of its own actions, which is better than pressing its controls yourself:\n${offered.map((x) => actionLine(x, t)).join('\n')}`;
    const looked = fresh && turns.length && turns[turns.length - 1].data != null;
    const body = JSON.stringify({ messages: msgs, max_tokens: 512, temperature: 0.2, cache_prompt: false, stream: false, chat_template_kwargs: { enable_thinking: false },
      response_format: { type: 'json_schema', json_schema: { schema: schemaFor(offered, appList, [...refs.keys()], t, looked) } } });
    let text = '';
    try { text = await model(body); } catch (e) { return end('model-failed'); }
    let o = null;
    try { o = JSON.parse(text); } catch (e) { o = null; }
    const said = (x) => JSON.stringify(x);
    if (o && o.tool === 'app_action') {
      // ---- the ninth tool (prototype): a declared action, its arguments checked, asked on a card, then run ----
      const action = (ACTIONS[o.app] || []).find((a) => a.id === o.action);
      const args = action && offered.some((x) => x.app === o.app && x.action === action) ? checkArgs(action, o.args, t) : null;
      if (!action || !args || typeof o.why !== 'string' || !o.why) { if (++bad >= 2) return end('model-error'); turns.push({ said: '{}', got: 'invalid: bad-argument' }); continue; }
      bad = 0;
      const mine = said({ tool: 'app_action', app: o.app, action: o.action, args: o.args });
      same = mine === last ? same + 1 : 1; last = mine;
      if (same > 1) return end('repeating');
      steps++;
      const step = { tool: 'app_action', args: { app: o.app, action: o.action, ...o.args }, why: o.why };
      if ((await confirm({ tool: 'app_action' }, step)) !== true) { if (++refused >= 3) return end('refused'); turns.push({ said: mine, got: 'refused: the person said no' }); continue; }
      let ok = true;
      if (front !== o.app) { const r = await res('open_app', { app: o.app }); ok = r.ok; if (ok) { front = o.app; await new Promise((z) => setTimeout(z, 700)); await readFront(); steps--; } }
      const fill = (s) => String(s).replace(/\{(\w+)\}/g, (m, k) => (args[k] != null ? args[k] : ''));
      for (const st of ok ? action.run : []) {
        let r = null;
        if (st.press) { const label = st.press.startsWith('{') ? fill(st.press) : t(st.press); const ref = refOf(label); r = ref ? await res('computer', { action: 'left_click', ref }) : { ok: false }; }
        else if (st.pressName) { const ref = refOf(fill(st.pressName)); r = ref ? await res('computer', { action: 'left_click', ref }) : { ok: false }; }
        else if (st.set) { const ref = refOf(t(st.set), ['textfield', 'textarea']); r = ref ? await res('set_value', { ref, value: fill(st.value) }) : { ok: false }; }
        else if (st.switch) { const ref = refOf(fill(st.switch), ['switch', 'checkbox']); r = ref ? await res('set_value', { ref, value: fill(st.value) }) : { ok: false }; }
        else if (st.type) r = await res('computer', { action: 'type', text: fill(st.type) });
        if (!r || !r.ok) { ok = false; break; }
      }
      step.ran = true; step.ok = ok;
      await new Promise((z) => setTimeout(z, 500));
      if (!ok) { if (++refused >= 3) return end('refused'); turns.push({ said: mine, got: 'refused: failed' }); fresh = false; continue; }
      refused = 0;
      turns.push({ said: mine, data: `the app did it: ${action.does}. The window in front now:\n${await readFront()}` });
      fresh = true;
      continue;
    }
    // ---- the eight tools, by the product's own reader ----
    const p = A.parseStep(text, 'approve');
    let error = p.ok ? '' : p.error;
    if (p.ok && (p.step.tool === 'click' || p.step.tool === 'set_value') && !refs.has(p.step.args.ref)) error = 'unknown-ref';
    if (p.ok && p.step.tool === 'open_app' && p.step.args.app === front && fresh) error = 'already-open';
    if (error) { if (++bad >= 2) return end('model-error'); turns.push({ said: '{}', got: `invalid: ${error}` }); continue; }
    bad = 0;
    const step = p.step;
    if (step.tool === 'done') return end('done', step.args.answer);
    const mine = said({ tool: step.tool, ...step.args });
    same = mine === last ? same + 1 : 1; last = mine;
    if (same > A.ALMA_SAME_MAX) return end('repeating');
    steps++;
    const write = A.ALMA_TOOLS[step.tool].risk === 'write';
    if (write && (await confirm({ tool: step.tool }, step)) !== true) { if (++refused >= 3) return end('refused'); turns.push({ said: mine, got: 'refused: the person said no' }); continue; }
    const r = A.resultOf(await call(A.mcpCall(step), step));
    if (!r.ok) { if (++refused >= 3) return end('refused'); turns.push({ said: mine, got: `refused: ${r.kind}` }); fresh = false; continue; }
    refused = 0;
    if (!write) {
      const v = step.tool === 'read_window' ? A.compactTree(r.text) : step.tool === 'windows' ? A.compactWindows(r.text) : step.tool === 'find' ? A.compactFind(r.text) : { text: r.text.slice(0, 2400) };
      if (v.refs) for (const [k, i] of v.refs) refs.set(k, i);
      turns.push({ said: mine, data: v.text });
      fresh = step.tool === 'read_window' || step.tool === 'windows';
      continue;
    }
    if (step.tool === 'open_app') front = step.args.app;
    await new Promise((z) => setTimeout(z, 500));
    const whole = step.tool === 'open_app' && hint && hint.whole && hint.app === step.args.app;
    turns.push({ said: mine, data: whole ? 'the app is open and in front. That is all the order asks for: answer with done.' : `done. The window in front now:\n${await readFront()}` });
    fresh = true;
  }
}
