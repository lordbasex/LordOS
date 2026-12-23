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

  const RAISES = 12;                  // a page that keeps covering us: we go away instead of fighting it
  const ours = new WeakSet();         // the key and the menu don't push each other down

  const plain = (e) => {
    const s = getComputedStyle(e);
    return parseFloat(s.opacity) >= 0.99 && s.filter === 'none' && s.mixBlendMode === 'normal' && s.clipPath === 'none'
      && (s.maskImage || 'none') === 'none' && s.visibility === 'visible';
  };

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
      const box = near && near.closest && near.closest('dialog[open]');
      mine = true;
      host.remove();
      (box || document.fullscreenElement || document.documentElement).append(host);
      host.setAttribute('popover', 'manual');
      try { host.showPopover(); } catch { /* no top layer: the z-index of a fixed element */ }
      if (eye) { seen = false; eye.unobserve(host); eye.observe(host); }
      settle();
      queueMicrotask(() => { mine = false; });
    };
    const close = () => {
      if (!open) return;
      open = false;
      watch.disconnect(); eye?.disconnect(); removeEventListener('beforetoggle', over, true);
      host.remove();
      onclose?.();
    };

    // Anything the page does to our element ends it. (Its children it can't reach.)
    const watch = new MutationObserver(() => { if (!mine) close(); });
    // The page put something else in the top layer after us: over us. Ours goes back on top and starts counting again.
    const over = (e) => {
      if (!open || ours.has(e.target) || e.newState !== 'open' || (near && e.target.contains?.(near))) return;
      if (++raised > RAISES) close(); else queueMicrotask(() => { if (open) put(); });
    };
    addEventListener('beforetoggle', over, true);

    let eye = null;
    try {
      if (EYE) eye = new IntersectionObserver((l) => { seen = l[l.length - 1].isVisible; }, { threshold: [0, 0.99], trackVisibility: true, delay: 100 });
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
        if (document.visibilityState !== 'visible' || !document.hasFocus()) return 'away';
        for (let e = host; e; e = e.parentElement) if (!plain(e)) return 'hidden';
        if (!seen) return 'covered';
        const r = el.getBoundingClientRect();
        if (r.width < 8 || r.height < 8 || r.left < 0 || r.top < 0 || r.right > innerWidth || r.bottom > innerHeight) return 'outside';
        // the button and what is written on it, not only the point that was clicked
        const inset = 3;
        const points = [[r.left + inset, r.top + inset], [r.right - inset, r.top + inset], [r.left + inset, r.bottom - inset],
          [r.right - inset, r.bottom - inset], [(r.left + r.right) / 2, (r.top + r.bottom) / 2]];
        for (const [x, y] of points) if (document.elementFromPoint(x, y) !== host) return 'covered';
        return null;
      },
    };
    return api;
  };

  // The field itself, at the moment of filling: seen, and not under something.
  pw.uncovered = function uncovered(el) {
    if (!pw.visible(el)) return false;
    const r = el.getBoundingClientRect();
    const x = (r.left + r.right) / 2, y = (r.top + r.bottom) / 2;
    if (x < 0 || y < 0 || x > innerWidth || y > innerHeight) return true;                 // scrolled away: the person saw it before
    // our own menu may be over the next field of the form: that doesn't count
    const top = el.getRootNode().elementsFromPoint(x, y).find((e) => !ours.has(e));
    if (!top || top === el) return true;
    // a label drawn over it, or an icon next to the text
    return !!top.closest && (top.contains(el) || [...(el.labels || [])].some((l) => l.contains(top)) || (el.parentElement && el.parentElement.contains(top)));
  };
})();
