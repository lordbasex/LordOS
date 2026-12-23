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

  // A field named "elements", "parentElement" or "getAttribute" hides that property of its form, and the page chooses the
  // names. So nothing of the page is read as a property of its own: only through the browser's functions, here.
  const getter = (proto, name) => { const g = Object.getOwnPropertyDescriptor(proto, name).get; return (e) => g.call(e); };
  const api = globalThis.browser ?? globalThis.chrome;
  let raw = null;
  function natives() {
    const N = Node.prototype, E = Element.prototype, D = Document.prototype;
    const parentNode = getter(N, 'parentNode'), slotOf = getter(E, 'assignedSlot');
    const owner = new Map([HTMLInputElement, HTMLButtonElement].map((c) => [c, getter(c.prototype, 'form')]));
    const all = (e, sel) => [...(e instanceof Element ? Element : e instanceof Document ? Document : DocumentFragment).prototype.querySelectorAll.call(e, sel)];
    const openRoot = getter(E, 'shadowRoot');
    // a component's inside, closed or not: only extensions can ask (a form never has one)
    const shadow = (e) => {
      if (e instanceof HTMLFormElement) return null;
      try { return (api?.dom?.openOrClosedShadowRoot ? api.dom.openOrClosedShadowRoot(e) : e.openOrClosedShadowRoot) || openRoot(e); } catch { return openRoot(e); }
    };
    const root = (e) => N.getRootNode.call(e);
    return {
      all, shadow, openRoot, root, contains: (a, b) => N.contains.call(a, b),
      attr: (e, name) => E.getAttribute.call(e, name),
      rect: (e) => E.getBoundingClientRect.call(e),
      closest: (e, sel) => E.closest.call(e, sel),
      matches: (e, sel) => E.matches.call(e, sel),
      sees: (e) => E.checkVisibility.call(e, { opacityProperty: true, visibilityProperty: true, contentVisibilityAuto: false }),
      connected: getter(N, 'isConnected'),
      base: () => getter(N, 'baseURI')(document),                       // where relative addresses start: the page can move it
      html: () => getter(D, 'documentElement')(document),
      body: () => getter(D, 'body')(document),
      full: () => getter(D, 'fullscreenElement')(document),
      active: () => getter(D, 'activeElement')(document),
      shown: () => getter(D, 'visibilityState')(document) === 'visible' && D.hasFocus.call(document),
      stack: (where, x, y) => [...(where instanceof Document ? D : ShadowRoot.prototype).elementsFromPoint.call(where, x, y)],
      // what the element is drawn inside of: its slot, its parent, or the element its shadow root belongs to
      around(e) {
        const slot = slotOf(e);
        if (slot) return slot;
        const up = parentNode(e);
        if (!up) return null;
        if (up instanceof ShadowRoot) return getter(ShadowRoot.prototype, 'host')(up);
        if (!(up instanceof Element)) return null;
        const inside = shadow(up);
        return (inside && all(inside, 'slot').find((s) => HTMLSlotElement.prototype.assignedElements.call(s).includes(e))) || up;
      },
      // every address the form can send to: its own, and that of any button or image that belongs to it, wherever it is
      actions(form) {
        const own = all(root(form), 'button[formaction], input[formaction]').filter((e) => [...owner].some(([c, f]) => e instanceof c && f(e) === form));
        return [E.getAttribute.call(form, 'action'), ...own.map((e) => E.getAttribute.call(e, 'formaction'))].filter(Boolean);
      },
    };
  }
  Object.defineProperty(pw, 'raw', { get: () => (raw ||= natives()) });

  const clean = (s, n = 160) => String(s || '').replace(/\s+/g, ' ').trim().slice(0, n);

  function labelOf(el) {
    const parts = [el.getAttribute('aria-label'), el.getAttribute('placeholder'), el.getAttribute('title')];
    for (const l of el.labels || []) parts.push(l.textContent);
    const by = el.getAttribute('aria-labelledby');
    if (by) for (const id of by.split(/\s+/).slice(0, 4)) parts.push(pw.raw.all(pw.raw.root(el), `#${CSS.escape(id)}`)[0]?.textContent);
    return clean(parts.filter(Boolean).join(' '));
  }

  // Whether the person can see the field: a size, on the page, not transparent, not clipped away, by the style of
  // everything around it too. What covers it is asked at the moment of filling (guard.js), not here.
  pw.visible = function visible(el) {
    const { raw } = pw;
    if (!raw.connected(el)) return false;
    const r = raw.rect(el);
    if (r.width < 24 || r.height < 10) return false;
    if (r.right + scrollX <= 0 || r.bottom + scrollY <= 0) return false;                 // parked off the page
    if (!raw.sees(el)) return false;
    let opacity = 1;
    for (let e = el, n = 0; e; e = raw.around(e)) {
      if (++n > 400) return false;
      const s = getComputedStyle(e);
      opacity *= parseFloat(s.opacity);
      if (opacity < 0.2 || /opacity\(/.test(s.filter) || (s.maskImage && s.maskImage !== 'none')) return false;
      if (e === el ? s.clipPath !== 'none' : s.overflow !== 'visible' && e !== raw.body() && e !== raw.html()) {
        if (e === el) return false;
        const b = raw.rect(e);
        if (b.width < 4 || b.height < 4) return false;
      }
    }
    return true;
  };

  function wordsOf(form) {
    const root = form || pw.raw.body();
    if (!root) return '';
    const parts = form ? ['id', 'name', 'action', 'aria-label'].map((a) => pw.raw.attr(form, a)) : [];
    for (const e of pw.raw.all(root, 'button, input[type=submit], h1, h2, legend, [role=button]').slice(0, 12)) parts.push(e.value || e.textContent);
    return clean(parts.filter(Boolean).join(' '), 400);
  }

  function inputs(root, out, depth) {
    for (const el of pw.raw.all(root, 'input')) { out.push(el); if (out.length >= 200) return; }
    if (depth < 4) for (const el of pw.raw.all(root, '*')) { const r = pw.raw.openRoot(el); if (r) inputs(r, out, depth + 1); }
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
