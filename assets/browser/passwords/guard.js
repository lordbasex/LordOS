// guard.js — the layer our menu is drawn in, and whether a click on it is really the person's
// (docs/PASSWORDS-BROWSER.md, "A page that wants our button pressed").
//
// The page can't read the layer (a closed shadow root) but it can try to have it clicked without being seen: make it
// or everything around it transparent, cover it except for the button, move it under the pointer. So a click counts only
// when the browser says a person made it, the layer has been still and in sight for a moment, and nothing is over it.
(() => {
  const pw = globalThis.lordosPw = globalThis.lordosPw || {};
  const SETTLE_MS = 450;
  const EYE = typeof IntersectionObserverEntry === 'function' && 'isVisible' in IntersectionObserverEntry.prototype;

  // Before any script of the page: a listener it adds later can't stop ours. A cover inside a shadow root is still not
  // announced to anybody; covers() looks for those.
  const layers = new Set();
  addEventListener('beforetoggle', (e) => { for (const f of layers) f(e); }, true);

  const RAISES = 12;                  // a page that keeps covering us: we go away instead of fighting it
  const ours = new WeakSet();         // the key and the menu don't push each other down

  const plain = (e) => {
    const s = getComputedStyle(e);
    return parseFloat(s.opacity) >= 0.99 && s.filter === 'none' && s.mixBlendMode === 'normal' && s.clipPath === 'none'
      && (s.maskImage || 'none') === 'none' && s.visibility === 'visible';
  };

  // Everything else in the top layer, also inside components: the only things that can be over ours.
  function covers(near) {
    const { raw } = pw;
    const out = [];
    const look = (where, depth) => {
      for (const e of raw.all(where, ':popover-open, :modal, :fullscreen')) if (!ours.has(e) && !(near && around(near, e))) out.push(e);
      if (depth < 8) for (const e of raw.all(where, '*')) { const r = ours.has(e) ? null : raw.shadow(e); if (r) look(r, depth + 1); }
    };
    look(document, 0);
    return out;
  }
  const around = (el, box) => { for (let e = el, n = 0; e && n < 400; e = pw.raw.around(e), n++) if (e === box) return true; return false; };
  // a page's transition is drawn over the top layer too
  const moving = () => { try { return pw.raw.matches(pw.raw.html(), ':active-view-transition'); } catch { return false; } };

  // Only LordOS's own styles count inside (":host" with !important wins over the page's style sheets).
  const HOST = ':host { all: initial !important; position: fixed !important; inset: auto !important; margin: 0 !important; padding: 0 !important;'
    + ' border: 0 !important; background: none !important; overflow: visible !important; opacity: 1 !important; visibility: visible !important; filter: none !important;'
    + ' transform: none !important; clip-path: none !important; mask: none !important; mix-blend-mode: normal !important; pointer-events: auto !important; }';

  // css: the layer's styles; place(layer): where it goes, called again when the page moves; onclose()
  pw.layer = function layer({ css, near, onclose }) {
    const host = document.createElement('div');
    const root = host.attachShadow({ mode: 'closed' });
    ours.add(host);
    let raised = 0;
    const sheet = new CSSStyleSheet();
    sheet.replaceSync(HOST + css);
    root.adoptedStyleSheets = [sheet];
    const pos = new CSSStyleSheet();
    root.adoptedStyleSheets = [sheet, pos];

    let since = Infinity;             // when it was last put in place, on top
    let seen = !EYE;                  // Chromium: whether the browser itself says nothing hides it (Firefox can't tell)
    let open = true;
    let mine = false;                 // our own changes of the element, for the observer

    const settle = () => { since = performance.now(); };
    const put = () => {
      // a modal dialog makes everything outside it inert: inside it, then
      const box = near && pw.raw.closest(near, 'dialog[open]');
      mine = true;
      host.remove();
      Element.prototype.append.call(box || pw.raw.full() || pw.raw.html(), host);
      host.setAttribute('popover', 'manual');
      try { host.showPopover(); } catch { /* no top layer: the z-index of a fixed element */ }
      if (eye) { seen = false; eye.unobserve(host); eye.observe(host); }
      settle();
      queueMicrotask(() => { mine = false; });
    };
    const close = () => {
      if (!open) return;
      open = false;
      watch.disconnect(); eye?.disconnect(); layers.delete(over);
      host.remove();
      onclose?.();
    };

    // Anything the page does to our element ends it. (Its children it can't reach.)
    const watch = new MutationObserver(() => { if (!mine) close(); });
    // The page put something else in the top layer after us: over us. Ours goes back on top and starts counting again.
    const over = (e) => {
      if (!open || ours.has(e.target) || e.newState !== 'open' || (near && around(near, e.target))) return;
      if (++raised > RAISES) close(); else queueMicrotask(() => { if (open) put(); });
    };
    layers.add(over);

    let eye = null;
    try {
      if (EYE) eye = new IntersectionObserver((l) => { seen = l.every((e) => e.isVisible); settle(); }, { threshold: [0, 0.99], trackVisibility: true, delay: 100 });
    } catch { seen = true; }

    const api = {
      root,
      show() {
        put();
        watch.observe(host, { attributes: true });
      },
      at(x, y) {
        pos.replaceSync(`:host { left: ${Math.round(x)}px !important; top: ${Math.round(y)}px !important; }`);
        settle();
      },
      settle,
      close,
      get open() { return open; },
      has: (e) => e === host,
      // null when the click counts, else why not
      refuse(ev, el) {
        if (!open || !ev.isTrusted) return 'untrusted';
        if (performance.now() - since < SETTLE_MS) return 'early';
        if (!pw.raw.shown()) return 'away';
        for (let e = host; e; e = pw.raw.around(e)) if (!plain(e)) return 'hidden';
        if (!seen || moving() || covers(near).length) return 'covered';
        const r = el.getBoundingClientRect();
        if (r.width < 8 || r.height < 8 || r.left < 0 || r.top < 0 || r.right > innerWidth || r.bottom > innerHeight) return 'outside';
        // the button and what is written on it, not only the point that was clicked
        const inset = 3;
        const points = [[r.left + inset, r.top + inset], [r.right - inset, r.top + inset], [r.left + inset, r.bottom - inset],
          [r.right - inset, r.bottom - inset], [(r.left + r.right) / 2, (r.top + r.bottom) / 2]];
        for (const [x, y] of points) if (pw.raw.stack(document, x, y)[0] !== host) return 'covered';
        return null;
      },
    };
    return api;
  };

  // The field itself, at the moment of filling: on the screen (it is brought there), seen, and not under something. What
  // may be over it: our own menu, a label of its own, or something small such as an icon.
  pw.uncovered = function uncovered(el) {
    const { raw } = pw;
    if (!pw.visible(el)) return false;
    let r = raw.rect(el);
    const out = () => r.left + r.width / 2 < 0 || r.top + r.height / 2 < 0 || r.left + r.width / 2 > innerWidth || r.top + r.height / 2 > innerHeight;
    if (out()) { Element.prototype.scrollIntoView.call(el, { block: 'nearest', inline: 'nearest', behavior: 'instant' }); r = raw.rect(el); }
    if (out()) return false;
    const over = raw.stack(raw.root(el), r.left + r.width / 2, r.top + r.height / 2).filter((e) => !ours.has(e));
    const at = over.indexOf(el);
    if (at < 0) return false;                                                               // clipped, or behind what isn't there to touch
    return over.slice(0, at).every((e) => {
      const b = raw.rect(e);
      return b.width * b.height < r.width * r.height / 2 || (e instanceof HTMLLabelElement && [...(el.labels || [])].includes(e));
    });
  };
})();
