// sshform.js — a profile's "send text at start" seen as a form, for an ssh connection (Preferences → General, the
// Form | Command switch). Pure; server/tests/terminal_sshform_test.mjs.
//
// The profile keeps the command, exactly as before: the form is a view over it. parseSsh reads one ssh command line into
// its parts, in their order and with the text each was written with; formOf shows the parts as fields; applyForm puts
// changed fields back (what the person didn't touch keeps its place and its spelling); buildSsh writes the line. So a
// command the form can show goes through command → form → command unchanged, apart from the spaces between its words.
// A command the form can't show faithfully (two lines, another program, a pipe, a variable, a remote command, an
// option given twice…) is refused with a reason, and stays a command.
//
// Nothing a field holds can become another command: every value is written as one shell word (quoted when it needs
// it), and a user, a host or a file that starts with "-" is refused, since ssh would read it as an option.
//
// There is no password field on purpose: a profile never holds a password (the Terminal offers the one kept in
// Passwords when ssh asks for it, SecretBar.jsx).

export const PROTOCOLS = ['ssh'];                    // the form's protocols; others can be added beside parseSsh/buildSsh
export const STRICT_VALUES = ['no', 'accept-new', 'yes', 'ask'];
const MAX_LEN = 4000;

// ssh's options that take no value, and those that take one (ssh(1), OpenSSH 9)
const BOOL_FLAGS = '46AaCfGgKkMNnqsTtVvXxYy';
const ARG_FLAGS = 'BbcDEeFIiJLlmOoPpQRSWw';
const KNOWN = { stricthostkeychecking: 'strict', userknownhostsfile: 'knownHosts', serveraliveinterval: 'aliveInterval', serveralivecountmax: 'aliveCount' };
const CANON = { strict: 'StrictHostKeyChecking', knownHosts: 'UserKnownHostsFile', aliveInterval: 'ServerAliveInterval', aliveCount: 'ServerAliveCountMax' };
const OPT_ORDER = ['strict', 'knownHosts', 'aliveInterval', 'aliveCount'];

const fail = (reason) => ({ ok: false, reason });
const SAFE = /^[A-Za-z0-9_@%+=:,./-]+$/;

// One value as one shell word. tilde: a leading "~" or "~/" is left for the shell to expand (a path the person typed).
export function shellWord(v, { tilde = false } = {}) {
  const s = String(v);
  if (tilde && (s === '~' || s.startsWith('~/'))) {
    const rest = s.slice(1);
    return `~${rest === '' || SAFE.test(rest) ? rest : `/${shellWord(rest.slice(1))}`}`;
  }
  if (s !== '' && SAFE.test(s)) return s;
  return `'${s.replace(/'/g, "'\\''")}'`;
}

// The line's words as a POSIX shell would split them, or why the form can't take it: anything the shell would do
// besides splitting words (a pipe, a list, a redirection, a variable, a command substitution, a glob, a comment) is
// refused. Each word: { v (its value), src (as written), tilde (starts with a "~" the shell expands) }.
export function shellWords(line) {
  const s = String(line);
  const out = [];
  let i = 0;
  const n = s.length;
  while (i < n) {
    while (i < n && (s[i] === ' ' || s[i] === '\t')) i++;
    if (i >= n) break;
    const start = i;
    let v = '', quotedStart = false;
    while (i < n && s[i] !== ' ' && s[i] !== '\t') {
      const c = s[i];
      if (c === "'") {
        const j = s.indexOf("'", i + 1);
        if (j < 0) return fail('quote');
        if (i === start) quotedStart = true;
        v += s.slice(i + 1, j);
        i = j + 1;
      } else if (c === '"') {
        if (i === start) quotedStart = true;
        i++;
        for (;;) {
          if (i >= n) return fail('quote');
          const d = s[i];
          if (d === '"') { i++; break; }
          if (d === '$' || d === '`') return fail('shell');
          if (d === '\\') {
            if (i + 1 >= n) return fail('quote');
            const e = s[i + 1];
            if (e === '\n') return fail('lines');
            v += e === '$' || e === '`' || e === '"' || e === '\\' ? e : `\\${e}`;
            i += 2;
          } else { v += d; i++; }
        }
      } else if (c === '\\') {
        if (i + 1 >= n) return fail('quote');
        if (i === start) quotedStart = true;
        v += s[i + 1];
        i += 2;
      } else if (';|&<>()`$*?{}!#\n\r'.includes(c)) {
        // ("[" and "]" pass: people write user@[2001:db8::1], and the form writes such a word quoted)
        return fail(c === '\n' || c === '\r' ? 'lines' : 'shell');
      } else { v += c; i++; }
    }
    const src = s.slice(start, i);
    // "~user" is another person's home: not something a field can show
    if (!quotedStart && v.startsWith('~') && v !== '~' && !v.startsWith('~/')) return fail('shell');
    out.push({ v, src, tilde: !quotedStart && (v === '~' || v.startsWith('~/')) });
  }
  return { ok: true, words: out };
}

const cleanLine = (text) => String(text == null ? '' : text).replace(/\\n/g, '\n').replace(/\r\n?/g, '\n').replace(/\n+$/, '').replace(/^\n+/, '');
const hasCtl = (s) => /[\x00-\x1f\x7f]/.test(s);

function optionOf(text) {
  const m = /^([A-Za-z][A-Za-z0-9]*)(?:\s*=\s*|\s+)([\s\S]*)$/.exec(text);
  return m ? { key: m[1], value: m[2] } : null;
}

// text → { ok: true, parts } | { ok: false, reason }
//   reasons: 'empty' (nothing yet: an empty form), 'lines', 'notSsh', 'shell', 'quote', 'remote' (a command to run on
//   the server), 'twice' (an option the form shows, given twice), 'noHost', 'shape' (anything else), 'long'
//   parts, in the line's order: { t: 'opt', id, key, value, w } (one of the four options the form shows; w: its words),
//   { t: 'port' | 'key' | 'login', value, w }, { t: 'dest', user, host, w }, { t: 'raw', w } (everything else)
export function parseSsh(text) {
  const line = cleanLine(text);
  if (!line.trim()) return fail('empty');
  if (line.length > MAX_LEN) return fail('long');
  if (line.includes('\n')) return fail('lines');
  const sw = shellWords(line);
  if (!sw.ok) return sw;
  const words = sw.words;
  if (!words.length) return fail('empty');
  if (words[0].v !== 'ssh' || words[0].src !== 'ssh') return fail('notSsh');
  const parts = [];
  const seen = {};
  const once = (k) => { if (seen[k]) return false; seen[k] = true; return true; };
  let i = 1;
  while (i < words.length) {
    const w = words[i];
    const v = w.v;
    if (v === '--') return fail('shape');
    if (v.length > 1 && v[0] === '-') {
      // a group of flags: -v, -Av, -p22, -oKey=Value; a flag that takes a value ends the group
      let j = 1, taken = null;
      while (j < v.length) {
        const f = v[j];
        if (BOOL_FLAGS.includes(f)) { j++; continue; }
        if (!ARG_FLAGS.includes(f)) return fail('shape');
        taken = { flag: f, attached: j + 1 < v.length ? v.slice(j + 1) : null, alone: j === 1 };
        break;
      }
      if (!taken) { parts.push({ t: 'raw', w: [w] }); i++; continue; }
      let value = taken.attached;
      const ws = [w];
      if (value === null) {
        if (i + 1 >= words.length) return fail('shape');
        value = words[i + 1].v;
        ws.push(words[i + 1]);
      }
      i += ws.length;
      // a flag the form shows, written by itself (not inside a group such as -vp 22)
      const own = taken.alone;
      const tilde = ws.length === 2 ? ws[1].tilde : false;
      if (own && taken.flag === 'p') { if (!once('port')) return fail('twice'); parts.push({ t: 'port', value, w: ws }); continue; }
      if (own && taken.flag === 'i') { if (!once('key')) return fail('twice'); parts.push({ t: 'key', value, tilde, w: ws }); continue; }
      if (own && taken.flag === 'l') { if (!once('login')) return fail('twice'); parts.push({ t: 'login', value, w: ws }); continue; }
      if (own && taken.flag === 'o') {
        const o = optionOf(value);
        const id = o ? KNOWN[o.key.toLowerCase()] : null;
        if (id) {
          if (!once(`o:${id}`)) return fail('twice');
          parts.push({ t: 'opt', id, key: o.key, value: o.value, w: ws });
          continue;
        }
      }
      parts.push({ t: 'raw', w: ws });
      continue;
    }
    // the first word that is not an option is where to connect; a second one would be a command for the server
    if (seen.dest) return fail('remote');
    seen.dest = true;
    if (/^ssh:\/\//i.test(v)) return fail('shape');
    const at = v.lastIndexOf('@');
    const user = at >= 0 ? v.slice(0, at) : '';
    const host = at >= 0 ? v.slice(at + 1) : v;
    if (!host || (at >= 0 && !user)) return fail('shape');
    parts.push({ t: 'dest', user, host, w: [w] });
    i++;
  }
  if (!seen.dest) return fail('noHost');
  if (seen.login && parts.find((p) => p.t === 'dest').user) return fail('twice');     // -l and user@: which one wins isn't a field's to say
  return { ok: true, parts };
}

const srcOf = (p) => p.w.map((x) => x.src).join(' ');

// parts → the command line (each part as it was written; a part made by applyForm has its words written fresh)
export function buildSsh(parts) {
  return ['ssh', ...parts.map(srcOf)].join(' ');
}

export const emptyForm = () => ({ protocol: 'ssh', user: '', host: '', port: '', auth: 'ask', keyFile: '',
  strict: { on: false, value: 'no' }, knownHosts: { on: false, value: '/dev/null' }, aliveInterval: { on: false, value: '60' },
  aliveCount: { on: false, value: '3' }, other: '' });

// parts → the form's fields
export function formOf(parts) {
  const f = emptyForm();
  const other = [];
  for (const p of parts || []) {
    if (p.t === 'dest') { f.host = p.host; if (p.user) f.user = p.user; }
    else if (p.t === 'login') f.user = p.value;
    else if (p.t === 'port') f.port = p.value;
    else if (p.t === 'key') { f.auth = 'key'; f.keyFile = p.value; }
    else if (p.t === 'opt') f[p.id] = { on: true, value: p.value };
    else other.push(srcOf(p));
  }
  f.other = other.join(' ');
  return f;
}

const isInt = (s, lo, hi) => /^[0-9]{1,6}$/.test(String(s)) && +s >= lo && +s <= hi;

// What is wrong with the fields, as codes ([] = the form makes a command): 'host', 'hostBad', 'userBad', 'port',
// 'keyFile', 'keyBad', 'strict', 'knownHosts', 'aliveInterval', 'aliveCount', 'other' (+ why: 'shell' | 'quote' | 'shape' …)
export function formErrors(form) {
  const f = { ...emptyForm(), ...(form || {}) };
  const errs = [];
  const word = (s) => typeof s === 'string' && s !== '' && !hasCtl(s) && !/\s/.test(s) && s[0] !== '-';
  if (!String(f.host || '').trim()) errs.push('host');
  else if (!word(f.host) || !(/^[A-Za-z0-9._:%-]+$/.test(f.host) || /^\[[A-Za-z0-9.:%-]+\]$/.test(f.host))) errs.push('hostBad');
  if (f.user && (!word(f.user) || !/^[A-Za-z0-9._\\@+-]+$/.test(f.user))) errs.push('userBad');
  if (f.port !== '' && !isInt(f.port, 1, 65535)) errs.push('port');
  if (f.auth === 'key') {
    const k = String(f.keyFile || '');
    if (!k.trim()) errs.push('keyFile');
    else if (hasCtl(k) || k[0] === '-') errs.push('keyBad');
  }
  if (f.strict?.on && !STRICT_VALUES.includes(String(f.strict.value).toLowerCase())) errs.push('strict');
  if (f.knownHosts?.on) { const k = String(f.knownHosts.value || ''); if (!k.trim() || hasCtl(k)) errs.push('knownHosts'); }
  if (f.aliveInterval?.on && !isInt(f.aliveInterval.value, 0, 86400)) errs.push('aliveInterval');
  if (f.aliveCount?.on && !isInt(f.aliveCount.value, 1, 1000)) errs.push('aliveCount');
  if (String(f.other || '').trim()) {
    const r = parseSsh(`ssh ${f.other} x.invalid`);
    // only options go there: nothing the form shows itself, and nothing that reads as where to connect
    if (!r.ok) errs.push('other');
    else if (r.parts.some((p) => p.t !== 'raw' && !(p.t === 'dest' && p.host === 'x.invalid' && !p.user))) errs.push('other');
  }
  return errs;
}

const fresh = (t, extra, srcs) => ({ t, ...extra, w: srcs.map((src) => ({ v: src, src, tilde: false })) });
const optPart = (id, key, value) => fresh('opt', { id, key, value }, ['-o', shellWord(`${key}=${value}`)]);

// The fields put back into the parts. What a field didn't change keeps its part as it was written; a changed one is
// written again; a new one goes to its usual place (the options first, then the port, the key and the other options,
// and where to connect last: ssh -o … -p … -i … … user@host). Returns { ok, parts, text } or { ok: false, errors }.
export function applyForm(parts, form) {
  const f = { ...emptyForm(), ...(form || {}) };
  const errors = formErrors(f);
  if (errors.length) return { ok: false, errors };
  const was = formOf(parts || []);
  let out = (parts || []).map((p) => ({ ...p }));
  const idx = (t, id) => out.findIndex((p) => p.t === t && (id === undefined || p.id === id));
  const destAt = () => idx('dest');
  const insertBeforeDest = (part, after) => {
    // after: the kinds this part comes after, when they stand before the destination
    const d = destAt();
    let at = d < 0 ? out.length : d;
    for (let i = 0; i < (d < 0 ? out.length : d); i++) if (after(out[i])) at = i + 1;
    if (d >= 0 && at > d) at = d;
    out.splice(at, 0, part);
  };

  // the four options
  for (const id of OPT_ORDER) {
    const now = f[id], old = was[id];
    const i = idx('opt', id);
    if (!now.on) { if (i >= 0) out.splice(i, 1); continue; }
    const value = id === 'strict' ? String(now.value).toLowerCase() : String(now.value).trim();
    if (i >= 0) { if (!old.on || old.value !== value) out[i] = optPart(id, out[i].key, value); continue; }
    const rank = OPT_ORDER.indexOf(id);
    const part = optPart(id, CANON[id], value);
    const first = out.findIndex((p) => p.t === 'opt' && OPT_ORDER.indexOf(p.id) > rank);
    const lastBefore = out.reduce((a, p, k) => (p.t === 'opt' && OPT_ORDER.indexOf(p.id) < rank ? k : a), -1);
    if (lastBefore >= 0) out.splice(lastBefore + 1, 0, part);
    else if (first >= 0) out.splice(first, 0, part);
    else out.splice(0, 0, part);
  }
  // the port
  {
    const i = idx('port');
    const port = String(f.port || '');
    if (!port) { if (i >= 0) out.splice(i, 1); }
    else if (i >= 0) { if (was.port !== port) out[i] = fresh('port', { value: port }, ['-p', port]); }
    else insertBeforeDest(fresh('port', { value: port }, ['-p', port]), (p) => p.t === 'opt');
  }
  // the key
  {
    const i = idx('key');
    if (f.auth !== 'key') { if (i >= 0) out.splice(i, 1); }
    else {
      const k = String(f.keyFile).trim();
      const part = fresh('key', { value: k, tilde: true }, ['-i', shellWord(k, { tilde: true })]);
      if (i >= 0) { if (was.keyFile !== k) out[i] = part; }
      else insertBeforeDest(part, (p) => p.t === 'opt' || p.t === 'port');
    }
  }
  // the other options: written again only when the field changed
  if (String(f.other || '').trim() !== String(was.other || '').trim()) {
    out = out.filter((p) => p.t !== 'raw');
    const text = String(f.other || '').trim();
    if (text) {
      const r = parseSsh(`ssh ${text} x.invalid`);
      const raws = r.parts.filter((p) => p.t === 'raw');
      const d = destAt();
      out.splice(d < 0 ? out.length : d, 0, ...raws);
    }
  }
  // who and where
  {
    const user = String(f.user || ''), host = String(f.host).trim();
    const li = idx('login');
    let d = destAt();
    if (li >= 0) {
      // the user was given with -l: it stays there
      if (!user) out.splice(li, 1);
      else if (was.user !== user) out[li] = fresh('login', { value: user }, ['-l', shellWord(user)]);
      d = destAt();
      const part = fresh('dest', { user: '', host }, [shellWord(host)]);
      if (d < 0) out.push(part); else if (was.host !== host) out[d] = part;
    } else {
      const part = fresh('dest', { user, host }, [shellWord(user ? `${user}@${host}` : host)]);
      if (d < 0) out.push(part);
      else if (was.host !== host || was.user !== user) out[d] = part;
    }
  }
  const text = buildSsh(out);
  // read back: what was written must be what the fields say
  const back = parseSsh(text);
  if (!back.ok) return { ok: false, errors: ['other'] };
  return { ok: true, parts: back.parts, text };
}

// The switch's question: can this "send text at start" be a form? { ok: true, form, parts } (an empty text is an empty
// form) | { ok: false, reason }
export function commandToForm(text) {
  const r = parseSsh(text);
  if (r.ok) {
    const form = formOf(r.parts);
    // a value a field would refuse (a host with odd characters, a port that is a name) stays a command
    if (formErrors(form).length) return fail('shape');
    return { ok: true, form, parts: r.parts };
  }
  if (r.reason === 'empty') return { ok: true, form: emptyForm(), parts: [] };
  return r;
}
