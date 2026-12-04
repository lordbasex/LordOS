// alma_eval_proto_b.mjs — PROTOTYPE, NOT APPROVED, NOT IN THE PRODUCT. Only tests/alma_eval.mjs --proto-b loads it.
//
// The question it answers with numbers (docs/HANDS.md "App skills", option B): how much better does a small local model
// do when, besides Alma's eight tools, it may ask an app for one of the app's own declared actions,
//
//     {"tool":"app_action","app":"calculator","action":"compute","args":{"expression":"12*8"},"why":"…"}
//
// A ninth tool is a new tool word and a new way to act: a change to AGENTS.md "Alma as a Hands client" that the
// maintainer has not approved. So nothing here is wired into lord-server, the shell or the SDK. The harness plays both
// sides around the product's own loop (runAlmaHands, unchanged): it offers the tool to the model (its own request: the
// product's text and tail, plus the tool, the actions of the apps the order may need, and their place in the schema),
// and when the model answers with an action it "runs" it by handing the loop, one after another and without asking the
// model in between, the very steps the action's button would take (open the app, press the control by the name the app
// draws it with, set a field, type): each of them then goes through the loop's guards and the card like any step. In the
// product an action would instead be run by the app itself, through the path its menu item uses, after ONE card that
// names the app, the action and the arguments; that design is in the report that came with this work.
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

// Which actions go with an order: those of the apps whose skills the order asks for, as the product's own retrieval
// picks them (sdk/almaskills.js guideFor gives lines "app: …"). Not the app in front's as such: offered with every
// order, an action was taken for orders that asked for nothing of the kind (a question, "order a pizza"), measured.
function offeredFor(guide) {
  const ids = new Set(guide.map((l) => l.split(':')[0]));
  const out = [];
  for (const app of ids) for (const action of ACTIONS[app] || []) out.push({ app, action });
  return out.slice(0, 8);
}
const actionLine = ({ app, action }, t) => {
  const args = Object.entries(action.args).map(([k, s]) => `"${k}":${s.type === 'choice' ? `<one of ${s.of.map((key) => `"${s.plain ? key : t(key)}"`).join(', ')}>` : s.type === 'expr' ? '"<the expression, like 12*8>"' : s.type === 'key' ? '"<the key, like 7>"' : '"<the text>"'}`).join(',');
  return `- {"tool":"app_action","app":"${app}","action":"${action.id}","args":{${args}},"why":"<reason>"} ${action.does}`;
};

// A model function for the product's loop (runAlmaHands' `model(messages, ctx)`) that also offers app_action.
// ask(body) → the model's text; t(key) → the app's label; onAction(step) is told each action taken (the harness's count)
export function protoModel({ ask, t, nonce, order, onAction = () => {} }) {
  let queue = null;                     // the action being carried out: { app, action, args, i, opened }
  const refIn = (data, name, roles) => {
    const f = A.foldText(name);
    for (const l of String(data || '').split('\n')) {
      const m = /^(ref_[0-9]+) ([a-z-]+) "(.*?)"(?: = ".*")?(?: \(.*\))?$/.exec(l);
      if (m && A.foldText(m[3]) === f && (!roles || roles.includes(m[2]))) return m[1];
    }
    return '';
  };
  const frontOf = (turns) => { for (let i = turns.length - 1; i >= 0; i--) { const m = /"tool":"open_app","app":"([a-z0-9-]+)"/.exec(turns[i].said); if (m && turns[i].data != null) return m[1]; const w = /\(id [^,]+, app ([a-z0-9-]+)\) in front/.exec(turns[i].data || ''); if (w) return w[1]; } return ''; };
  // the next of the action's steps as one of the product's own, or null when it cannot be made (the control is not there)
  const nextStep = (turns) => {
    const q = queue, newest = turns.length ? turns[turns.length - 1].data || '' : '';
    const why = q.why;
    if (frontOf(turns) !== q.app) { if (q.opened) return null; q.opened = true; return { tool: 'open_app', app: q.app, why }; }
    const st = q.action.run[q.i++];
    const fill = (x) => String(x).replace(/\{(\w+)\}/g, (m, k) => (q.args[k] != null ? q.args[k] : ''));
    if (st.type) return { tool: 'type', text: fill(st.type), why };
    const name = st.press ? (st.press.startsWith('{') ? fill(st.press) : t(st.press)) : st.pressName ? fill(st.pressName) : st.set ? t(st.set) : fill(st.switch);
    const ref = refIn(newest, name, st.set ? ['field'] : st.switch ? ['switch', 'checkbox'] : null);
    if (!ref) return null;
    return st.set || st.switch ? { tool: 'set_value', ref, value: fill(st.value), why } : { tool: 'click', ref, why };
  };
  return async (messages, ctx) => {
    // an action under way: its next step, with no question to the model (taken: the step ran; null: it cannot go on)
    const take = () => { const st = nextStep(ctx.turns); if (!st || queue.i >= queue.action.run.length) queue = st && queue.i < queue.action.run.length ? queue : null; return st; };
    if (queue) { const st = take(); if (st) return JSON.stringify(st); }
    const offered = offeredFor(ctx.extra.guide || []);
    const msgs = A.messagesFor(order, ctx.turns, nonce, 'approve', { ...ctx.extra, guide: [] });
    const last = msgs[msgs.length - 1];
    if (offered.length) {
      // the actions, where the product puts the apps' notes: after the order, just before the question
      const cut = Math.max(last.content.lastIndexOf('\nAnswer with the next step'), last.content.lastIndexOf('\nIf what was done so far'));
      const block = `\nAn app can be asked to do one of its own actions, which is better than pressing its controls yourself:\n${offered.map((x) => actionLine(x, t)).join('\n')}`;
      last.content = cut >= 0 ? last.content.slice(0, cut) + block + last.content.slice(cut) : last.content + block;
    }
    const refs = [...new Set(ctx.turns.flatMap((x) => String(x.data || '').match(/\bref_[0-9]{1,6}\b/g) || []))];
    const looked = ctx.extra.fresh && ctx.turns.length && ctx.turns[ctx.turns.length - 1].data != null;
    const body = JSON.stringify({ messages: msgs, max_tokens: 512, temperature: 0.2, cache_prompt: false, stream: false, chat_template_kwargs: { enable_thinking: false },
      response_format: { type: 'json_schema', json_schema: { schema: schemaFor(offered, ctx.extra.apps || [], refs, t, looked) } } });
    const text = await ask(body);
    let o = null;
    try { o = JSON.parse(text); } catch (e) { o = null; }
    if (!o || o.tool !== 'app_action') return text;
    // ---- the ninth tool (prototype): a declared action of an offered app, its arguments checked, then its steps ----
    const action = (ACTIONS[o.app] || []).find((x) => x.id === o.action);
    const args = action && offered.some((x) => x.app === o.app && x.action === action) ? checkArgs(action, o.args, t) : null;
    if (!action || !args || typeof o.why !== 'string' || !o.why.trim() || o.why.length > 200 || /[\n\r]/.test(o.why)) return '{"tool":"app_action"}';      // no step: the loop's reader drops it
    onAction({ app: o.app, action: o.action, args: o.args });
    queue = { app: o.app, action, args, i: 0, opened: false, why: o.why.trim() };
    const st = take();
    return st ? JSON.stringify(st) : '{"tool":"app_action"}';
  };
}
