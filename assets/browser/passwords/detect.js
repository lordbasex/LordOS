// detect.js — which fields of a page are a sign-in, a new account, a password change or a 2FA code.
//
// Two halves: read() turns the page's inputs into plain descriptions (this is the only part that touches the DOM), and
// classify() decides on those descriptions alone, so the node tests run it over the same fixture pages the browsers do.
// A field the person can't see is never described as visible, and nothing invisible is ever filled.
/* exported in the content scripts' own world: globalThis.lordosPw */
(() => {
  const pw = globalThis.lordosPw = globalThis.lordosPw || {};

  const USER = /user|usuario|usu[aá]rio|login|log.?in|e-?mail|correo|account|cuenta|conta\b|identif|benutzer|utilisateur|dni|cpf|tel[eé]f|phone|n[uú]mero de cliente/i;
  const NOT_USER = /search|buscar|busca\b|pesquis|query|coupon|cup[oó]n|promo|zip|postal|captcha|comment|coment|subject|asunto|assunto/i;
  const NEWS = /newsletter|subscri|suscri|inscrev|bolet[ií]n|novedades|novidades/i;
  const CODE = /otp|2fa|mfa|totp|one.?time|verification.?code|c[oó]digo|security.?code|auth.?code|\btoken\b|passcode/i;
  const CARD = /cvv|cvc|csc|card|tarjeta|cart[aã]o/i;
  const NEW = /\bnew\b|new.?pass|nueva|nova|create|crear|criar|choose|eleg[ií]|escolha/i;
  const AGAIN = /confirm|repeat|repet|again|re.?type|re.?enter|verify|otra vez|de nuevo|novamente/i;
  const OLD = /current|old|actual|anterior|atual|antigua/i;
  const SIGNUP = /sign.?up|regist|create.{0,12}account|crear.{0,12}cuenta|criar.{0,12}conta|join|reg[ií]strate|cadastr/i;
  const SIGNIN = /sign.?in|log.?in|iniciar|ingres|entrar|acceder|acessar/i;
  const TEXTY = new Set(['text', 'email', 'tel', 'number', '']);

  // One group of fields (a form, or the fields outside any form) → what it is.
  // f: { i, type, name, id, ac (autocomplete), label, visible, usable, max, mode }
  function group(fields, words) {
    const seen = fields.filter((f) => f.visible && f.usable);
    const hint = (f) => `${f.name} ${f.id} ${f.label}`;
    const ac = (f) => f.ac.split(/\s+/);
    const out = { kind: 'none', user: null, password: null, fresh: [], code: null };
    if (seen.some((f) => ac(f).some((a) => a.startsWith('cc-')))) {
      if (!seen.some((f) => ac(f).some((a) => a === 'current-password' || a === 'username'))) return out;
    }
    const isCode = (f) => ac(f).includes('one-time-code') || ((f.type === 'text' || f.type === 'tel' || f.type === 'number' || f.type === 'password' || !f.type)
      && CODE.test(hint(f)) && !/zip|postal|area|country|promo|discount|descuento/i.test(hint(f)) && (f.mode === 'numeric' || (f.max > 0 && f.max <= 10)));
    const passwords = seen.filter((f) => f.type === 'password' && !isCode(f) && !CARD.test(hint(f)) && !ac(f).some((a) => a.startsWith('cc-')));
    const texts = seen.filter((f) => TEXTY.has(f.type));

    const code = seen.filter(isCode);
    if (!passwords.length && code.length) {
      // six boxes with one digit each: the first one takes the whole code in every such widget we have seen
      out.kind = 'code'; out.code = code[0].i;
      return out;
    }

    const userOf = (before) => {
      const list = texts.filter((f) => (before === null || f.i < before) && !isCode(f) && !NOT_USER.test(hint(f)));
      return list.find((f) => ac(f).includes('username')) || list.find((f) => ac(f).includes('email'))
        || [...list].reverse().find((f) => f.type === 'email' || USER.test(hint(f)))
        || (before === null ? null : list[list.length - 1]) || null;
    };

    if (!passwords.length) {
      const u = userOf(null);
      const step = u && (ac(u).includes('username') || (texts.length <= 2 && SIGNIN.test(words)));
      if (step && !NEWS.test(words) && !NEWS.test(hint(u)) && !(SIGNUP.test(words) && !SIGNIN.test(words))) { out.kind = 'user'; out.user = u.i; }
      return out;
    }

    const fresh = passwords.filter((f) => ac(f).includes('new-password'));
    const current = passwords.filter((f) => ac(f).includes('current-password'));
    const user = userOf(passwords[0].i);
    out.user = user ? user.i : null;
    if (passwords.length >= 3 || (current.length && fresh.length) || (passwords.length === 2 && OLD.test(hint(passwords[0])) && !AGAIN.test(hint(passwords[1])))) {
      const old = current[0] || passwords[0];
      out.kind = 'change'; out.password = old.i;
      out.fresh = passwords.filter((f) => f !== old).slice(0, 2).map((f) => f.i);
      return out;
    }
    if (passwords.length === 2) {
      out.kind = 'signup'; out.fresh = passwords.map((f) => f.i);
      return out;
    }
    const only = passwords[0];
    if (fresh.length || (!current.length && (NEW.test(hint(only)) || (SIGNUP.test(words) && !SIGNIN.test(words))))) {
      out.kind = 'signup'; out.fresh = [only.i];
      return out;
    }
    out.kind = 'login'; out.password = only.i;
    return out;
  }

  // page: { fields: […, each with its form's number], forms: { number: the words on its headings and buttons },
  // title: the page's own headings, for a form that doesn't say what it is }
  pw.classify = function classify(page) {
    const by = new Map();
    for (const f of page.fields) { if (!by.has(f.form)) by.set(f.form, []); by.get(f.form).push(f); }
    const out = [];
    for (const [form, fields] of by) {
      const own = page.forms[form] || '';
      const g = group(fields, SIGNIN.test(own) || SIGNUP.test(own) ? own : `${own} ${page.title || ''}`);
      if (g.kind !== 'none') out.push({ form, ...g });
    }
    return out;
  };

  // ---- the DOM side ----

  // A field named "elements" or "getAttribute" hides that property of its form, and the page chooses the names: a form is
  // only ever read through the browser's own functions.
  const getter = (proto, name, e) => Object.getOwnPropertyDescriptor(proto, name).get.call(e);
  pw.raw = {
    attr: (e, name) => Element.prototype.getAttribute.call(e, name),
    all: (e, sel) => [...(e instanceof Element ? Element : e instanceof Document ? Document : DocumentFragment).prototype.querySelectorAll.call(e, sel)],
    elements: (form) => [...getter(HTMLFormElement.prototype, 'elements', form)],
    base: () => getter(Node.prototype, 'baseURI', document),           // where relative addresses start: the page can move it
    contains: (a, b) => Node.prototype.contains.call(a, b),
  };

  const clean = (s, n = 160) => String(s || '').replace(/\s+/g, ' ').trim().slice(0, n);

  function labelOf(el) {
    const parts = [el.getAttribute('aria-label'), el.getAttribute('placeholder'), el.getAttribute('title')];
    for (const l of el.labels || []) parts.push(l.textContent);
    const by = el.getAttribute('aria-labelledby');
    if (by) for (const id of by.split(/\s+/).slice(0, 4)) parts.push(el.getRootNode().getElementById?.(id)?.textContent);
    return clean(parts.filter(Boolean).join(' '));
  }

  // Whether the person can see the field: a size, on the page, not transparent, not clipped away, by the style of
  // everything around it too. What covers it is asked at the moment of filling (guard.js), not here.
  pw.visible = function visible(el) {
    if (!el.isConnected) return false;
    const r = el.getBoundingClientRect();
    if (r.width < 24 || r.height < 10) return false;
    if (r.right + scrollX <= 0 || r.bottom + scrollY <= 0) return false;                 // parked off the page
    if (el.checkVisibility && !el.checkVisibility({ opacityProperty: false, visibilityProperty: true, contentVisibilityAuto: false })) return false;
    let opacity = 1;
    for (let e = el; e; e = e.parentElement || (e.getRootNode() instanceof ShadowRoot ? e.getRootNode().host : null)) {
      const s = getComputedStyle(e);
      opacity *= parseFloat(s.opacity);
      if (opacity < 0.2 || (s.clipPath !== 'none' && e === el)) return false;
      if (e !== el && s.overflow !== 'visible' && e !== document.body && e !== document.documentElement) {
        const b = e.getBoundingClientRect();
        if (b.width < 4 || b.height < 4) return false;
      }
    }
    return true;
  };

  function wordsOf(form) {
    const root = form || document.body;
    if (!root) return '';
    const parts = form ? ['id', 'name', 'action', 'aria-label'].map((a) => pw.raw.attr(form, a)) : [];
    for (const e of pw.raw.all(root, 'button, input[type=submit], h1, h2, legend, [role=button]').slice(0, 12)) parts.push(e.value || e.textContent);
    return clean(parts.filter(Boolean).join(' '), 400);
  }

  function inputs(root, out, depth) {
    for (const el of pw.raw.all(root, 'input')) { out.push(el); if (out.length >= 200) return; }
    if (depth < 4) for (const el of pw.raw.all(root, '*')) if (el.shadowRoot) inputs(el.shadowRoot, out, depth + 1);
  }

  // → { page, els }: the descriptions and, by index, the elements they describe
  pw.read = function read(doc = document) {
    const els = [];
    inputs(doc, els, 0);
    const forms = new Map([[null, 0]]);
    const fields = els.map((el, i) => {
      if (!forms.has(el.form)) forms.set(el.form, forms.size);
      return {
        i, form: forms.get(el.form), type: (el.type || '').toLowerCase(), name: clean(el.name, 80), id: clean(el.id, 80),
        ac: (el.getAttribute('autocomplete') || '').toLowerCase(), label: labelOf(el), mode: (el.inputMode || '').toLowerCase(),
        max: el.maxLength > 0 ? el.maxLength : 0, usable: !el.disabled && !el.readOnly, visible: pw.visible(el),
      };
    });
    const words = {};
    for (const [form, n] of forms) words[n] = wordsOf(form);
    const title = clean([doc.title, ...pw.raw.all(doc, 'h1, h2').slice(0, 4).map((e) => e.textContent)].join(' '), 300);
    return { page: { fields, forms: words, title }, els, forms: [...forms.keys()] };
  };

  pw.find = function find() {
    const { page, els, forms } = pw.read();
    const at = (i) => (i === null ? null : els[i]);
    return pw.classify(page).map((g) => ({
      kind: g.kind, form: forms[g.form], user: at(g.user), password: at(g.password), code: at(g.code), fresh: g.fresh.map(at),
    }));
  };
})();
