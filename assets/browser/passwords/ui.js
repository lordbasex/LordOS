// ui.js — what the extension draws in a page: the key in a field, the menu under it and the "Save?" card. LordOS's look
// (themes/default/tokens.js), light and dark, built node by node (a site's Trusted Types refuses HTML strings).
(() => {
  const pw = globalThis.lordosPw = globalThis.lordosPw || {};
  const api = globalThis.browser ?? globalThis.chrome;
  const msg = pw.msg = (k, ...subs) => api.i18n.getMessage(k, subs.map(String)) || k;
  const rtl = () => (api.i18n.getMessage('@@bidi_dir') === 'rtl' ? 'rtl' : 'ltr');

  const LOOK = `
    .box { --text: #1d1d1f; --dim: rgba(60,60,67,.72); --bg: #f6f6f8; --line: rgba(0,0,0,.12); --hover: rgba(0,0,0,.06);
      --control: #e3e3e8; --accent: #0a6fdb; --warn: #a14f00; --warnbg: rgba(255,159,10,.16); --edge: rgba(0,0,0,.16);
      color-scheme: light; box-sizing: border-box; color: var(--text); background: var(--bg); border: 1px solid var(--edge); border-radius: 12px;
      box-shadow: 0 10px 32px rgba(0,0,0,.24), 0 1px 3px rgba(0,0,0,.12); font: 13px/1.35 Inter, system-ui, sans-serif; text-align: start; }
    @media (prefers-color-scheme: dark) { .box { --text: #f5f5f7; --dim: rgba(235,235,245,.66); --bg: #26262b; --line: rgba(255,255,255,.1);
      --hover: rgba(255,255,255,.09); --control: #3f3f46; --accent: #0a84ff; --warn: #ffb340; --warnbg: rgba(255,159,10,.14); --edge: rgba(255,255,255,.16);
      color-scheme: dark; box-shadow: 0 10px 32px rgba(0,0,0,.55); } }
    .box *, .key * { box-sizing: border-box; }
    button { all: unset; box-sizing: border-box; cursor: default; font: inherit; color: inherit; }
    button:focus-visible { outline: 2px solid var(--accent, #0a84ff); outline-offset: 1px; }
    svg { display: block; fill: none; stroke: currentColor; stroke-width: 1.6; stroke-linecap: round; stroke-linejoin: round; }
    .dim { color: var(--dim); } .cut { overflow-wrap: anywhere; }`;

  const h = pw.h = (tag, cls, ...kids) => {
    const e = document.createElement(tag);
    if (cls) e.className = cls;
    for (const k of kids) if (k !== null && k !== undefined && k !== false) e.append(k);
    return e;
  };
  const NS = 'http://www.w3.org/2000/svg';
  const ICONS = {
    key: ['M10.6 9.4a3.6 3.6 0 1 0-2-2L3 13v2.4h2.6v-1.8h1.8v-1.8z', 'M12.2 5.8h.01'],
    user: ['M9 9a3 3 0 1 0 0-6 3 3 0 0 0 0 6z', 'M3.4 15.4a5.6 5.6 0 0 1 11.2 0'],
    lock: ['M4.5 8.2h9v6.6h-9z', 'M6.2 8V6a2.8 2.8 0 0 1 5.6 0v2'],
    warn: ['M9 3 16 15H2z', 'M9 7.4v3.2', 'M9 12.8h.01'],
    dice: ['M3.5 3.5h11v11h-11z', 'M6.6 6.6h.01', 'M11.4 11.4h.01', 'M9 9h.01'],
    find: ['M8 13a5 5 0 1 0 0-10 5 5 0 0 0 0 10z', 'M11.8 11.8 15 15'],
    clock: ['M9 15.5a6.5 6.5 0 1 0 0-13 6.5 6.5 0 0 0 0 13z', 'M9 5.6V9l2.3 1.5'],
  };
  const icon = pw.icon = (name, size = 18) => {
    const s = document.createElementNS(NS, 'svg');
    s.setAttribute('viewBox', '0 0 18 18'); s.setAttribute('width', size); s.setAttribute('height', size); s.setAttribute('aria-hidden', 'true');
    for (const d of ICONS[name]) { const p = document.createElementNS(NS, 'path'); p.setAttribute('d', d); s.append(p); }
    return s;
  };

  // ---- the key at the end of a field ----
  pw.key = function key(field, onopen) {
    const layer = pw.layer({
      near: field,
      css: `${LOOK} .key { width: 24px; height: 24px; display: grid; place-items: center; border-radius: 7px; color: #0a6fdb; background: rgba(255,255,255,.92);
        box-shadow: 0 0 0 1px rgba(0,0,0,.12); } .key:hover { background: #fff; }
        @media (prefers-color-scheme: dark) { .key { color: #7cc0ff; background: rgba(44,44,50,.94); box-shadow: 0 0 0 1px rgba(255,255,255,.18); } .key:hover { background: #3a3a40; } }`,
    });
    const b = h('button', 'key', icon('key', 16));
    b.tabIndex = -1;                                    // the keyboard's way is the arrow in the field, and the toolbar's shortcut
    b.setAttribute('aria-label', msg('openMenu'));
    b.title = msg('openMenu');
    // a click here gives nothing away: it only opens the menu, whose own clicks are checked
    b.addEventListener('mousedown', (e) => e.preventDefault());
    b.addEventListener('click', (e) => { if (e.isTrusted) onopen(); });
    layer.root.append(b);
    const place = () => {
      const r = field.getBoundingClientRect();
      const end = getComputedStyle(field).direction === 'rtl' ? r.left + 5 : r.right - 29;
      layer.at(end, r.top + (r.height - 24) / 2);
    };
    place();
    layer.show();
    return { layer, place };
  };

  // ---- the menu ----
  const MENU = `${LOOK}
    .box { width: 320px; max-width: calc(100vw - 16px); padding: 6px; }
    .head { display: flex; align-items: center; gap: 7px; padding: 5px 8px 7px; color: var(--dim); font-size: 12px; }
    .head svg { color: var(--accent); flex: none; } .head .cut { flex: 1; }
    /* names and addresses are never cut short: what isn't seen can't be agreed to */
    .row { display: flex; align-items: center; gap: 10px; width: 100%; padding: 7px 8px; border-radius: 8px; min-height: 42px; }
    .row:hover, .row:focus-visible { background: var(--hover); } .row > svg { flex: none; color: var(--accent); }
    .row > div { flex: 1; min-width: 0; } .row b { display: block; font-weight: 600; } .row span { font-size: 12px; }
    .off { opacity: .62; } .line { height: 1px; margin: 5px 8px; background: var(--line); }
    .note { display: flex; gap: 8px; margin: 2px 4px 6px; padding: 8px 10px; border-radius: 8px; background: var(--warnbg); overflow-wrap: anywhere; } .note svg { flex: none; color: var(--warn); }
    .small { padding: 2px 10px 8px; color: var(--dim); font-size: 12px; overflow-wrap: anywhere; } .text { padding: 6px 8px 8px; overflow-wrap: anywhere; } .code { font: 13px/1.4 ui-monospace, monospace; }
    .acts { display: flex; flex-wrap: wrap; justify-content: flex-end; gap: 6px; padding: 4px; }
    .act { padding: 6px 12px; border-radius: 7px; background: var(--control); text-align: center; } .act:hover { filter: brightness(.95); } .main { background: var(--accent); color: #fff; }`;

  // blocks: [{ head } | { note } | { text } | { small } | { row: { icon, title, sub, run, off (not a button), dim } } | { line } | { acts: [{ label, main, run }] }]
  function build(layer, blocks, refused) {
    const box = h('div', 'box');
    box.dir = rtl();
    box.setAttribute('role', 'dialog');
    box.setAttribute('aria-label', msg('name'));
    const act = (b, run) => {
      b.addEventListener('mousedown', (e) => e.preventDefault());
      b.addEventListener('click', (e) => {
        const why = layer.refuse(e, b);
        if (why) { refused?.(why); return; }
        run();
      });
    };
    for (const k of blocks) {
      if (k.head) box.append(h('div', 'head', icon('key', 15), h('span', 'cut', k.head)));
      else if (k.line) box.append(h('div', 'line'));
      else if (k.note) box.append(h('div', 'note', icon('warn', 16), h('div', '', k.note)));
      else if (k.small) box.append(h('div', 'small', k.small));
      else if (k.text) { const t = h('div', k.mono ? 'text code' : 'text', k.text); if (k.mono) t.dir = 'ltr'; box.append(t); } else if (k.row) {
        const r = k.row;
        const sub = r.sub ? h('span', 'dim cut', r.sub) : null;
        if (sub) sub.style.display = 'block';
        const e = h(r.off ? 'div' : 'button', r.dim ? 'row off' : 'row', icon(r.icon), h('div', '', h('b', 'cut', r.title), sub));
        if (!r.off) act(e, r.run);
        box.append(e);
      } else if (k.acts) {
        const line = h('div', 'acts');
        for (const a of k.acts) { const b = h('button', a.main ? 'act main' : 'act', a.label); act(b, a.run); line.append(b); }
        box.append(line);
      }
    }
    return box;
  }

  function keys(layer, box, back) {
    const list = () => [...box.querySelectorAll('button')];
    box.addEventListener('keydown', (e) => {
      if (!e.isTrusted) return;
      const all = list(), at = all.indexOf(layer.root.activeElement);
      if (e.key === 'Escape') { layer.close(); back?.focus(); } else if (e.key === 'ArrowDown') all[(at + 1) % all.length]?.focus();
      else if (e.key === 'ArrowUp') all[(at - 1 + all.length) % all.length]?.focus();
      else return;
      e.preventDefault(); e.stopPropagation();
    });
  }

  pw.menu = function menu(field, blocks, { focus, onclose } = {}) {
    const layer = pw.layer({ near: field, css: MENU, onclose });
    let box = null;
    const place = () => {
      const r = field.getBoundingClientRect();
      const b = box.getBoundingClientRect();
      const wide = b.width || 320, tall = b.height || 120;
      let x = getComputedStyle(field).direction === 'rtl' ? r.right - wide : r.left;
      let y = r.bottom + 6;
      if (y + tall > innerHeight - 8 && r.top - tall - 6 > 8) y = r.top - tall - 6;
      x = Math.max(8, Math.min(x, innerWidth - wide - 8));
      y = Math.max(8, Math.min(y, innerHeight - tall - 8));
      layer.at(x, y);
    };
    const set = (list, take) => {
      const next = build(layer, list, () => layer.settle());
      if (box) box.replaceWith(next); else layer.root.append(next);
      box = next;
      keys(layer, box, field);
      if (layer.open && box.isConnected) place();
      if (take) box.querySelector('button')?.focus();
    };
    set(blocks);
    layer.at(0, 0);
    layer.show();
    place();
    if (focus) box.querySelector('button')?.focus();
    return { layer, place, set };
  };

  // ---- "Save?" at the top corner of the page ----
  pw.card = function card(blocks, onclose) {
    const layer = pw.layer({ css: `${MENU} .box { width: 340px; padding: 8px; }`, onclose });
    let box = null;
    const set = (list) => {
      const next = build(layer, list, () => layer.settle());
      if (box) box.replaceWith(next); else layer.root.append(next);
      box = next;
      box.setAttribute('aria-live', 'polite');
      keys(layer, box, null);
    };
    const place = () => layer.at(rtl() === 'rtl' ? 12 : innerWidth - Math.min(340, innerWidth - 16) - 12, 12);
    set(blocks);
    place();
    layer.show();
    return { layer, set, place };
  };
})();
