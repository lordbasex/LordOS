// almaskills.js — what an app says it can do, as knowledge for Alma's small model (docs/HANDS.md "App skills"; pure,
// tested by server/tests/alma_hands_model_test.mjs). Measured with tests/alma_eval.mjs before it was kept.
//
// A small local model cannot work out from a tree of controls what an app is for, the way a large agent does. So an
// app may declare its few everyday actions in its manifest.json, as data:
//
//   "skills": [{ "id": "new-note",                       [a-z][a-z0-9-]*, unique in the app
//                "risk": "write" | "read",
//                "how": "To make a new note: open_app notes, then click the button \"{t:notes.new}\".",
//                "say": { "en": ["new note", …], "es": ["nueva nota", …], "pt": ["nova nota", …] } }]
//
// `how` is one English sentence for the model, in terms of Alma's own tools (open_app, click, set_value, type); a
// control is named by the locale key the app itself draws it with ({t:notes.new}), so the name the model is told is
// the name on the screen in the person's language and cannot drift from the app. `say` holds a few ways people ask for
// it, used only to pick which apps' notes go with an order (the request has room for a few lines, not for 30 apps).
//
// This is knowledge, never a way to act: a skill adds no tool and runs nothing. What the model proposes after reading
// it is one of the same eight steps, read by the same strict reader and asked on the same card.
//
//   skillsOf(app)                     the app's well-formed skills (anything else is dropped)
//   declaredSkills(app)               whose skills are read at all: a system app's
//   appWords(app)                     the ways it is asked for, for the guard on open_app
//   guideFor(order, apps, { front, t, max })   → lines for the request (lord.hands.almaAsk's context `guide`), at most `max`
//       apps: [{ id, name, skills }] (the launcher's); front: the app of the window in front; t(key) → the label
import { foldText } from './almahandsmodel.js';
import { utf8Length } from './utf8.js';

export const SKILL_LINE_MAX = 400;      // bytes of one line (llm/agent.h LLM_AGENT_GUIDE_LINE)
export const SKILL_LINES_MAX = 8;       // lines for one order
export const SKILL_APPS_MAX = 3;        // apps whose notes go with one order

const ID = /^[a-z][a-z0-9-]{0,31}$/;
const clean = (s) => typeof s === 'string' && s.length > 0 && s.length <= 400 && !/[\u0000-\u001f\u007f-\u009f\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff]/.test(s);
// a label of the app's own locale files: one line, no direction override (the joiners some scripts write with are fine)
const label = (s) => s.length <= 200 && !/[\x00-\x1f\x7f-\x9f]/.test(s) && ![...s].some((c) => { const u = c.codePointAt(0); return (u >= 0x202a && u <= 0x202e) || (u >= 0x2066 && u <= 0x2069) || u === 0x2028 || u === 0x2029 || u === 0xfeff; });
export function skillsOf(app) {
  const out = [], seen = new Set();
  for (const s of app && Array.isArray(app.skills) ? app.skills : []) {
    if (!s || typeof s !== 'object' || !ID.test(s.id || '') || seen.has(s.id) || (s.risk !== 'write' && s.risk !== 'read') || !clean(s.how)) continue;
    const say = {};
    for (const [lang, list] of Object.entries(s.say && typeof s.say === 'object' ? s.say : {})) {
      if (/^[A-Za-z-]{2,12}$/.test(lang) && Array.isArray(list)) say[lang] = list.filter((x) => clean(x) && x.length <= 80).slice(0, 8);
    }
    seen.add(s.id);
    // needs: what the order must hold for this skill to be carried out; one closed word, 'number' (a time, how many minutes)
    out.push({ id: s.id, risk: s.risk, how: s.how, say, ...(s.needs === 'number' ? { needs: 'number' } : {}) });
    if (out.length >= 12) break;
  }
  return out;
}

// the ways an app is asked for (every skill's `say`, every language), apart by |: for the loop's guard on open_app
// (sdk/almahandsmodel.js related): "calculate 12 times 8" may open the calculator though it does not name it
export const appWords = (app) => skillsOf(app).flatMap((s) => Object.values(s.say).flat()).join('|');

const bytes = (s) => utf8Length(s);
// (a number written against its word is two words: "10minutos")
const words = (s) => foldText(s).replace(/(\p{N})(\p{L})/gu, '$1 $2').replace(/(\p{L})(\p{N})/gu, '$1 $2').split(/[^\p{L}\p{N}]+/u).filter((w) => w.length >= 3);
// two words are the same thing said two ways (nota, notas; calcula, calcular): they share their first five letters, or
// the whole of the shorter one when it has four ("minus" is not "minutos": four letters alike made the calculator's
// note go with every order about minutes)
const alike = (a, b) => { if (a === b) return true; const n = Math.min(5, a.length, b.length); return n >= 4 && a.slice(0, n) === b.slice(0, n); };
// own: the words of the app's own name. A phrase is asked for when the order has every word of it, and at least one
// of them in a word that is not the app's name: "open the Calculator" does not ask to "calculate" (they start alike),
// "calculá 12 por 8" does.
// → how many words of the phrase the order has (0: it is not asked for)
const shares = (ow, phrase, own = []) => { const pw = words(phrase); return pw.length > 0 && pw.every((p) => ow.some((o) => alike(o, p))) && pw.some((p) => ow.some((o) => alike(o, p) && !own.includes(o))) ? pw.length : 0; };

// the skills that are read of an app the launcher lists: a system app's only (the manifests LordOS is verified with).
// The one rule for Alma's loop (almahands.js) and for the page that lists them (Settings → AI → Hands → Skills).
export const declaredSkills = (app) => (app && app.system ? app.skills : null);

// `how` with each {t:key} as the app's own label for it; null when a key has no label (the sentence would name nothing)
export function skillHow(skill, t) {
  let ok = true;
  const how = skill.how.replace(/\{t:([A-Za-z0-9_.-]{1,80})\}/g, (m, key) => {
    const v = typeof t === 'function' ? t(key) : null;
    if (typeof v !== 'string' || !v || v === key || !label(v)) { ok = false; return ''; }
    return v.replace(/["{}<>]/g, ' ').trim();
  });
  return ok ? how : null;
}
// the line the model is given: the app's id and that sentence; null when it names nothing or is too long
export function skillLine(app, skill, t) {
  const how = skillHow(skill, t);
  if (how === null) return null;
  const line = `${app.id}: ${how}`;
  return bytes(line) <= SKILL_LINE_MAX ? line : null;
}

// (2026-12-04) A skill that needs a number (an alarm's time, a timer's minutes) asked for by an order that has none:
// the note is not how to do it but that the detail is missing, so the model asks instead of setting an hour of its own
// (measured: with the how-to before it, neither model asked). A number is a digit or a number word of English, Spanish
// or Portuguese; an order in another language that writes its number as a word is asked about, which costs one answer.
const NUMBER_WORDS = new Set(('two three four five six seven eight nine ten eleven twelve fifteen twenty thirty forty half quarter noon midnight '
  + 'dos tres cuatro cinco seis siete ocho nueve diez once doce quince veinte treinta cuarenta media mediodia medianoche cuarto '
  + 'dois duas quatro sete oito nove dez onze doze quinze vinte trinta quarenta meia meio meianoite').split(' '));
export const hasNumber = (order) => /\p{N}/u.test(String(order)) || foldText(order).split(/[^\p{L}]+/u).some((w) => NUMBER_WORDS.has(w));
export const NEEDS_LINE = 'This order does not say the time or the number it needs. Press nothing and open nothing: answer with done and "ask", one short question for it.';

// Which notes go with this order: the skills it asks for in somebody's words (of the apps it names first, then of the
// app in front, then of any other), at most SKILL_APPS_MAX apps. An order that asks for none of them gets none (an
// order that only names an app, "open Notes", has nothing to do in it; the notes of the app in front were tried for
// every order and drew the model to that app: "order a pizza" opened Files). → lines, the best match first.
export function guideFor(order, apps, { front = '', t = null, max = SKILL_LINES_MAX } = {}) {
  const ow = words(order);
  const folded = ` ${foldText(order).replace(/[^\p{L}\p{N}]+/gu, ' ')} `;
  const scored = [];
  for (const app of Array.isArray(apps) ? apps : []) {
    const skills = skillsOf(app);
    if (!skills.length || typeof app.id !== 'string') continue;
    const isNamed = [app.name, app.id].some((n) => typeof n === 'string' && n && folded.includes(` ${foldText(n).replace(/[^\p{L}\p{N}]+/gu, ' ').trim()} `));
    const own = words(`${typeof app.name === 'string' ? app.name : ''} ${app.id}`);
    // each skill by its best phrase; when one is asked for in two words or more ("alarma para minutos"), a skill
    // of the same app that only one word brought ("alarmas": its tabs) is left out, and the best goes first
    const got = skills.map((s) => ({ s, n: Math.max(0, ...Object.values(s.say).flat().map((p) => shares(ow, p, own))) })).filter((x) => x.n > 0);
    const top = Math.max(0, ...got.map((x) => x.n));
    const asked = got.filter((x) => top < 2 || x.n >= 2).sort((a, b) => b.n - a.n).map((x) => x.s);
    if (asked.length) scored.push({ app, named: isNamed, score: asked.length + (isNamed ? 4 : 0) + (app.id === front ? 2 : 0), skills: asked });
  }
  scored.sort((a, b) => b.score - a.score);
  // an order that names an app is about that app: a likeness of words with another app's skill is not taken
  const mine = scored.some((x) => x.named) ? scored.filter((x) => x.named) : scored;
  const from = mine.slice(0, SKILL_APPS_MAX);
  const lines = [];
  for (const { app, skills } of from) {
    if (skills.some((s) => s.needs === 'number') && skills[0].needs === 'number' && !hasNumber(order)) { if (lines.length < Math.min(max, SKILL_LINES_MAX)) lines.push(`${app.id}: ${NEEDS_LINE}`); continue; }
    for (const s of skills.slice(0, 3)) {
      const line = skillLine(app, s, t);
      if (line && lines.length < Math.min(max, SKILL_LINES_MAX)) lines.push(line);
    }
  }
  return lines;
}
