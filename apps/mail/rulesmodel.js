// rulesmodel.js — Mail's rules (Mail roadmap stage 6, docs/MAIL.md "Rules"), the pure part
// (server/tests/mail_rules_model_test.mjs). lord-maild runs them (server/src/mail/rules.c, rulesd.c); this file edits them
// in the accounts file and reads a rule written in plain words, by fixed rules (es, en, pt), never by the model.
//
// A rule: { id, name, on, acct ('' every account), when: ['new'] | ['manual'] | both, match: 'all' | 'any',
//           if: [{ field, op, value }], unless: [...], do: { move?: folder, trash?, junk?, read?, flag?, label?: 1..6, stop? } }
//
//   FIELDS, OPS_OF[field], ACTIONS, RULES_MAX
//   rulesOf(cfg)                  the valid rules, in order
//   ruleOk(rule)                  as lord-maild checks it (rules.c rule_parse)
//   newRule(list)                 an empty rule with a fresh id
//   saveRule(cfg, rule)           replaced (same id) or added at the end
//   removeRule(cfg, id), moveRule(cfg, id, delta)
//   parseRuleWords(text)          { rule } | { error: 'action' | 'condition' | 'unclear' }
//   condValue(rule) / placeOf(rule)  helpers for describing a rule

export const FIELDS = ['from', 'to', 'subject', 'body', 'any', 'att', 'list'];
export const OPS_OF = {
  from: ['contains', 'is', 'domain', 'not'], to: ['contains', 'is', 'domain', 'not'], subject: ['contains', 'is', 'not'],
  body: ['contains', 'not'], any: ['contains', 'not'], att: [], list: [],
};
export const ACTIONS = ['move', 'trash', 'junk', 'read', 'flag', 'label'];
export const RULES_MAX = 100;
export const CONDS_MAX = 8;
export const VALUE_MAX = 159;

const idOk = (s) => typeof s === 'string' && /^[A-Za-z0-9_-]{1,23}$/.test(s);
// eslint-disable-next-line no-control-regex
const ctl = /[\u0000-\u001f\u007f]/;

function condOk(c) {
  if (!c || !FIELDS.includes(c.field)) return false;
  if (c.field === 'att' || c.field === 'list') return true;
  const op = c.op || 'contains';
  if (!OPS_OF[c.field].includes(op)) return false;
  const v = String(c.value ?? '').trim();
  return v.length > 0 && v.length <= VALUE_MAX && !ctl.test(v);
}

export function ruleOk(r) {
  if (!r || !idOk(r.id)) return false;
  if (r.acct && !idOk(String(r.acct)) && !/^[A-Za-z0-9_-]{1,39}$/.test(String(r.acct))) return false;
  const when = r.when ?? ['new'];
  if (!Array.isArray(when) || when.some((w) => w !== 'new' && w !== 'manual')) return false;
  const ifs = r.if || [], uns = r.unless || [];
  if (!Array.isArray(ifs) || !ifs.length || ifs.length > CONDS_MAX || !ifs.every(condOk)) return false;
  if (!Array.isArray(uns) || uns.length > CONDS_MAX || !uns.every(condOk)) return false;
  const d = r.do || {};
  const places = (d.move ? 1 : 0) + (d.trash ? 1 : 0) + (d.junk ? 1 : 0);
  if (places > 1) return false;
  if (d.move != null && (typeof d.move !== 'string' || !d.move.trim() || d.move.length >= 512 || ctl.test(d.move))) return false;
  if (d.label != null && d.label !== 0 && !(Number.isInteger(d.label) && d.label >= 1 && d.label <= 6)) return false;
  return !!(places || d.read || d.flag || d.label);
}

export function rulesOf(cfg) {
  const out = [], seen = new Set();
  for (const r of Array.isArray(cfg?.rules) ? cfg.rules : []) {
    if (out.length >= RULES_MAX || !ruleOk(r) || seen.has(r.id)) continue;
    seen.add(r.id);
    out.push(r);
  }
  return out;
}

export function newRule(list = []) {
  let n = list.length + 1;
  while (list.some((r) => r.id === `r${n}`)) n++;
  return { id: `r${n}`, name: '', on: true, acct: '', when: ['new'], match: 'all', if: [{ field: 'from', op: 'contains', value: '' }], unless: [], do: { read: false } };
}

// a rule as it goes to the file: trimmed values, no empty conditions, the actions that are set
export function cleanRule(r) {
  const cond = (c) => (c.field === 'att' || c.field === 'list' ? { field: c.field, op: 'is', value: '' } : { field: c.field, op: c.op || 'contains', value: String(c.value || '').trim() });
  const d = {};
  const src = r.do || {};
  if (src.move) d.move = String(src.move);
  else if (src.trash) d.trash = true;
  else if (src.junk) d.junk = true;
  if (src.read) d.read = true;
  if (src.flag) d.flag = true;
  if (src.label) d.label = Number(src.label);
  if (src.stop) d.stop = true;
  const when = (r.when || ['new']).filter((w) => w === 'new' || w === 'manual');
  return {
    id: r.id, name: String(r.name || '').trim().slice(0, 80), on: r.on !== false, acct: r.acct || '', when: when.length ? when : ['manual'],
    match: r.match === 'any' ? 'any' : 'all',
    if: (r.if || []).filter((c) => c.field === 'att' || c.field === 'list' || String(c.value || '').trim()).map(cond),
    unless: (r.unless || []).filter((c) => c.field === 'att' || c.field === 'list' || String(c.value || '').trim()).map(cond),
    do: d,
  };
}

export function saveRule(cfg, rule) {
  const list = rulesOf(cfg);
  const r = cleanRule(rule);
  if (!ruleOk(r)) return { cfg, ok: false };
  const i = list.findIndex((x) => x.id === r.id);
  if (i < 0 && list.length >= RULES_MAX) return { cfg, ok: false };
  const next = i < 0 ? [...list, r] : list.map((x) => (x.id === r.id ? r : x));
  return { cfg: { ...cfg, rules: next }, ok: true };
}

export const removeRule = (cfg, id) => ({ ...cfg, rules: rulesOf(cfg).filter((r) => r.id !== id) });

export function moveRule(cfg, id, delta) {
  const list = rulesOf(cfg);
  const i = list.findIndex((r) => r.id === id), j = i + delta;
  if (i < 0 || j < 0 || j >= list.length) return cfg;
  const next = [...list];
  [next[i], next[j]] = [next[j], next[i]];
  return { ...cfg, rules: next };
}

// ---- a rule in plain words (Alma's "create rule", and the Rules section's "Write it in words") ----
//
// "regla: cuando llegue correo de facturas@luz.com, movelo a Facturas"
// "rule: mail from @newsletter.com goes to Junk"
// "siempre marcá como leído lo que tenga asunto Promo"
// "regra: e-mails de banco.com.br para a pasta Banco"
const fold = (s) => String(s || '').toLowerCase().normalize('NFD').replace(/[̀-ͯ]/g, '');
const has = (s, alt) => new RegExp(`(?<![\\p{L}\\p{N}])(?:${alt})(?![\\p{L}\\p{N}])`, 'u').test(s);

export const RULE_INTENT = '(regla|rule|regra|filtro|filter|siempre|always|sempre|cada vez que|whenever|toda vez que|cuando llegue|cuando lleguen|when .{1,40} (arrives?|comes? in)|quando chegar|quando chegarem)';

export function isRuleOrder(text) {
  return has(fold(text).replace(/\s+/g, ' '), RULE_INTENT);
}

// the words that end a value ("de facturas@luz.com movelo a Facturas": the value is "facturas@luz.com")
const STOPW = 'y|and|e|to|a|al|para|en|in|into|como|as|que|with|con|com|then|luego|depois|movelo|movelos|movela|mover|move|mova|goes|go|va|van|vai|vao|' +
  'marca|marcalo|marcalos|marcar|mark|marque|archiva|archivalo|archivalos|archive|arquiva|borra|borralo|delete|elimina|apaga|manda|mandalo|' +
  'lleva|llevalo|carpeta|folder|pasta|siempre|always|sempre|newsletter|newsletters|boletin|boletines';

// the raw text after a keyword, up to the next separator word, with its original case
function after(raw, s, keys) {
  const re = new RegExp(`(?:^|[\\s,:;])(?:${keys})\\s+["“]?([^"”,;]+?)["”]?(?=\\s+(?:${STOPW})(?![\\p{L}\\p{N}])|[,;.](?:\\s|$)|$)`, 'u');
  const m = re.exec(s);
  if (!m) return '';
  // the same span in the original text
  const start = m.index + m[0].indexOf(m[1]);
  return raw.slice(start, start + m[1].length).trim();
}

export function parseRuleWords(text) {
  const raw = String(text || '').trim().slice(0, 400).replace(/^\s*(regla|rule|regra|filtro|filter)\s*[:,-]?\s*/i, '');
  // fold keeps the same length for Latin text (it only drops combining marks after NFD): work on the NFC original
  const base = raw.normalize('NFC');
  const s = fold(base);
  if (s.length !== base.length) return { error: 'unclear' };
  const conds = [];
  const from = after(base, s, 'de|del|desde|from|do|da|dos|das|remitente|sender');
  if (from && !has(fold(from), 'asunto|subject|assunto')) {
    const f = from.replace(/^(?:correo|correos|mail|mails|emails?|e-mails?|mensajes?)\s+/i, '');
    if (/^@?[a-z0-9-]+(\.[a-z0-9-]+)+$/i.test(f)) conds.push({ field: 'from', op: f.includes('@') && !f.startsWith('@') ? 'is' : 'domain', value: f.replace(/^@/, '').toLowerCase() });
    else if (/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(f)) conds.push({ field: 'from', op: 'is', value: f.toLowerCase() });
    else if (f.length >= 2) conds.push({ field: 'from', op: 'contains', value: f });
  }
  const subj = after(base, s, 'asunto|subject|assunto|con asunto|with subject|com assunto|titulo|title');
  const subj2 = subj.replace(/^(dice|diga|says|say|diz|contiene|contains|contem|es|is|e)\s+/i, '');
  if (subj2) conds.push({ field: 'subject', op: 'contains', value: subj2 });
  const word = after(base, s, 'que contenga|que contengan|containing|que contenha|que contem|que diga|that says|que diga|mencione|mentions');
  if (word) conds.push({ field: 'any', op: 'contains', value: word });
  if (has(s, 'con adjuntos?|with attachments?|com anexos?')) conds.push({ field: 'att', op: 'is', value: '' });
  if (has(s, 'newsletters?|boletines|boletim|listas? de correo|mailing lists?|promociones|promocoes')) conds.push({ field: 'list', op: 'is', value: '' });
  const d = {};
  if (has(s, 'spam|junk|no deseado|lixo eletronico')) d.junk = true;
  else if (has(s, 'papelera|trash|lixeira|borra|borralo|borralos|borrar|elimina|eliminar|delete|apaga|apagar|excluir')) d.trash = true;
  else if (has(s, 'archiva|archivalo|archivalos|archivar|archive|arquiva|arquivar')) d.move = 'Archive';
  else {
    // the folder: after "folder" words first ("va a la carpeta Juan"), then after "move … to"
    let to = after(base, s, 'a la carpeta|a carpeta|to the folder|to folder|into the folder|into folder|para a pasta|para pasta|na pasta|en la carpeta|carpeta|folder|pasta');
    if (!to && has(s, 'move|mueve|muevelo|mover|movelo|movelos|mova|lleva|llevalo|goes|go|va|van|vai|vao|manda|mandalo')) to = after(base, s, 'to|into|a|al|para|en');
    if (to) d.move = to.replace(/^(la|el|the|a|o)\s+/i, '');
  }
  if (has(s, 'marca(?:r|lo|los)? como leidos?|marcalo como leido|mark (?:it |them )?as read|marcar como lidos?|marque como lidos?|leidos?|as read')) d.read = true;
  if (has(s, 'destaca|destacalo|flag|flagged|bandera|sinaliza|sinalizar')) d.flag = true;
  if (!conds.length) return { error: 'condition' };
  if (!d.move && !d.trash && !d.junk && !d.read && !d.flag) return { error: 'action' };
  const rule = { id: 'new', name: '', on: true, acct: '', when: ['new'], match: 'all', if: conds.slice(0, CONDS_MAX), unless: [], do: d };
  return ruleOk({ ...rule, id: 'r0' }) ? { rule } : { error: 'unclear' };
}

// one line that says what a rule does, from the t() strings the caller passes (Settings and Alma's card)
export function describeRule(r, t) {
  const cond = (c) => (c.field === 'att' || c.field === 'list' ? t(`mail.rules.field.${c.field}`)
    : `${t(`mail.rules.field.${c.field}`)} ${t(`mail.rules.op.${c.op || 'contains'}`)} “${c.value}”`);
  const join = (l) => l.map(cond).join(` ${t(r.match === 'any' ? 'mail.rules.d.or' : 'mail.rules.d.and')} `);
  const d = r.do || {};
  const acts = [];
  if (d.move) acts.push(`${t('mail.rules.act.move')} ${d.move}`);
  if (d.trash) acts.push(t('mail.rules.act.trash'));
  if (d.junk) acts.push(t('mail.rules.act.junk'));
  if (d.read) acts.push(t('mail.rules.act.read'));
  if (d.flag) acts.push(t('mail.rules.act.flag'));
  const unless = (r.unless || []).length ? ` ${t('mail.rules.d.unless', { what: r.unless.map(cond).join(` ${t('mail.rules.d.or')} `) })}` : '';
  return t('mail.rules.d.line', { cond: join(r.if || []), acts: acts.join(', ') }) + unless;
}
