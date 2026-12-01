// quotemodel.js — the original message inside a reply or a forward, with its look (docs/MAIL.md "The original, as it
// looked"; server/tests/mail_quote_model_test.mjs). Pure: no SDK, no lord.*.
//
// A reply written in HTML mode keeps the original as it was read, not flattened to text. What goes out is never the
// original's own HTML: it is written again here from the safe tree lord-maild's sanitizer made of it (html.h: blocks,
// tables, styled text, images, the links it cleaned), the same tree the reading pane draws. So what the sanitizer
// took out stays out (scripts, styles, forms, events, tracking pixels, hidden text, links that are not http, https or
// mailto), and every text and attribute is escaped here.
//
//   quotable(tree)                 can this tree go in a reply? (a valid tree, within QUOTE_MAX_TREE)
//   treeToHtml(tree)               the tree as HTML, or null (not a tree, too deep, over QUOTE_MAX_HTML)
//   previewTree(tree)              the tree as the compose window shows it: what will be sent
//   originalOf(quote, msg)         the compose window's "original" block from a draft's quote, or null
//   originalHtml(orig)             the header line(s) and the original, quoted in a reply, as it was in a forward
//   originalText(orig)             the same for the text/plain part
//   withOriginal(html, text, orig) both parts of the message with the original after the person's own words
//   packOriginal(orig), unpackOriginal(o)   the block as the outbox and a recovery copy keep it (the tree as a string)
//
// Pictures: a remote one keeps its address (the recipient's own mail program decides, as ours does); one that came
// inside the original (cid:) or as data: is not sent again: its description stands in for it.

export const QUOTE_MAX_TREE = 600000;        // characters of the tree's JSON (it also travels in the window's arguments)
export const QUOTE_MAX_HTML = 1500000;       // characters of the HTML written from it
// A message held for Undo send or scheduled keeps the compose window's state in lord-maild's outbox, the original in
// it (outbox.h OUTBOX_SRC_MAX, 2 MB, re-serialized there). So the tree and the text together stay well under it,
// counted as the worst JSON can make of them (a character outside ASCII as a six-byte \uXXXX escape).
export const QUOTE_MAX_STORED = 1200000;
function storedCost(str) {
  let n = 0;
  for (let i = 0; i < str.length; i++) n += str.charCodeAt(i) < 128 ? 1 : 6;
  return n;
}
const MAX_DEPTH = 120;

const esc = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]))
  // control characters have no place in what we send
  .replace(/[\u0000-\u0008\u000b\u000c\u000e-\u001f\u007f]/g, '');
const num = (v, max) => { const n = Number(v); return Number.isFinite(n) && n > 0 ? Math.min(max, Math.round(n)) : 0; };

// "#rrggbb" or "#rrggbbaa" (the sanitizer's only color forms) as CSS; anything else is no color
function css(c) {
  if (typeof c !== 'string') return '';
  if (/^#[0-9a-f]{6}$/i.test(c)) return c.toLowerCase();
  const m = /^#([0-9a-f]{6})([0-9a-f]{2})$/i.exec(c);
  if (!m) return '';
  const n = parseInt(m[1], 16);
  return `rgba(${n >> 16},${(n >> 8) & 255},${n & 255},${(parseInt(m[2], 16) / 255).toFixed(2)})`;
}

const hrefOk = (h) => typeof h === 'string' && h.length <= 4000 && /^(https?:\/\/|mailto:)[^\s<>"'`\\]+$/i.test(h);
const srcOk = (h) => typeof h === 'string' && h.length <= 4000 && /^https?:\/\/[^\s<>"'`\\]+$/i.test(h);

export function quotable(tree) {
  if (!tree || typeof tree !== 'object' || tree.v !== 1 || !Array.isArray(tree.blocks) || !tree.blocks.length) return false;
  try { return JSON.stringify(tree).length <= QUOTE_MAX_TREE; } catch (e) { return false; }
}

// the styles of a block, a table or a cell (html.c bstyle_json)
function boxCss(s, extra = '') {
  if (!s || typeof s !== 'object') return extra;
  const o = [];
  const bg = css(s.bg);
  if (bg) o.push(`background-color:${bg}`);
  if (s.a === 'c') o.push('text-align:center'); else if (s.a === 'e') o.push('text-align:right');
  if (Array.isArray(s.p) && s.p.length === 4) o.push(`padding:${s.p.map((v) => `${num(v, 200)}px`).join(' ')}`);
  if (num(s.mt, 60)) o.push(`margin-top:${num(s.mt, 60)}px`);
  if (num(s.mb, 60)) o.push(`margin-bottom:${num(s.mb, 60)}px`);
  if (num(s.wp, 100)) o.push(`width:${num(s.wp, 100)}%`); else if (num(s.w, 4000)) o.push(`width:${num(s.w, 4000)}px`);
  if (num(s.mwp, 100)) o.push(`max-width:${num(s.mwp, 100)}%`); else if (num(s.mw, 4000)) o.push(`max-width:${num(s.mw, 4000)}px`);
  if (num(s.nw, 4000)) o.push(`min-width:${num(s.nw, 4000)}px`);
  if (num(s.h, 2000)) o.push(`min-height:${num(s.h, 2000)}px`);
  if (num(s.bw, 8)) o.push(`border:${num(s.bw, 8)}px solid ${css(s.bc) || '#cccccc'}`);
  if (num(s.bt, 8)) o.push(`border-top:${num(s.bt, 8)}px solid ${css(s.btc) || '#cccccc'}`);
  if (num(s.bb, 8)) o.push(`border-bottom:${num(s.bb, 8)}px solid ${css(s.bbc) || '#cccccc'}`);
  if (num(s.bl, 8)) o.push(`border-left:${num(s.bl, 8)}px solid ${css(s.blc) || '#cccccc'}`);
  if (num(s.r, 40)) o.push(`border-radius:${num(s.r, 40)}px`);
  if (s.ac) o.push('margin-left:auto', 'margin-right:auto'); else if (s.fe) o.push('margin-left:auto');
  if (s.ib) o.push('display:inline-block');
  if (s.pre) o.push('white-space:pre-wrap');
  if (extra) o.push(extra);
  return o.join(';');
}
const attr = (style) => (style ? ` style="${esc(style)}"` : '');

function textCss(s) {
  if (!s || typeof s !== 'object') return '';
  const o = [];
  if (s.b) o.push('font-weight:bold');
  if (s.i) o.push('font-style:italic');
  const deco = [s.u ? 'underline' : '', s.st ? 'line-through' : ''].filter(Boolean).join(' ');
  if (deco) o.push(`text-decoration:${deco}`); else if (s.nu) o.push('text-decoration:none');
  if (s.mono) o.push('font-family:monospace');
  const c = css(s.c), bg = css(s.bg);
  if (c) o.push(`color:${c}`);
  if (bg) o.push(`background-color:${bg}`);
  if (num(s.fs, 96)) o.push(`font-size:${num(s.fs, 96)}px`);
  if (num(s.lh, 200)) o.push(`line-height:${num(s.lh, 200)}px`); else if (num(s.lm, 500)) o.push(`line-height:${(num(s.lm, 500) / 100).toFixed(2)}`);
  if (s.nr) o.push('white-space:nowrap');
  return o.join(';');
}

export function treeToHtml(tree) {
  if (!tree || typeof tree !== 'object' || !Array.isArray(tree.blocks)) return null;
  const links = Array.isArray(tree.links) ? tree.links : [];
  const remote = Array.isArray(tree.remote) ? tree.remote : [];
  let size = 0, over = false;
  const put = (s) => { size += s.length; if (size > QUOTE_MAX_HTML) over = true; return s; };
  // a link by its index: the cleaned address the sanitizer kept ("h"), only http, https or mailto
  const open = (l) => { const h = Number.isInteger(l) && l >= 0 ? links[l]?.h : null; return hrefOk(h) ? `<a href="${esc(h)}">` : ''; };

  function node(n, depth) {
    if (over || !n || typeof n !== 'object') return '';
    if (depth > MAX_DEPTH) { over = true; return ''; }
    const kids = () => (Array.isArray(n.c) ? n.c.map((k) => node(k, depth + 1)).join('') : '');
    switch (n.t) {
      case 'x': {
        if (typeof n.x !== 'string' || !n.x) return '';
        const a = open(n.l);
        const st = textCss(n.s);
        const txt = esc(n.x).replace(/\n/g, '<br>');
        return put(`${a}${st ? `<span${attr(st)}>${txt}</span>` : txt}${a ? '</a>' : ''}`);
      }
      case 'br': return put('<br>');
      case 'hr': return put('<hr style="border:none;border-top:1px solid #cccccc;margin:8px 0">');
      case 'img': {
        const src = typeof n.src === 'string' ? n.src : '';
        const alt = typeof n.alt === 'string' ? n.alt.slice(0, 200) : '';
        const a = open(n.l);
        const m = /^r:(\d+)$/.exec(src);
        const url = m ? remote[Number(m[1])] : null;
        let h;
        if (srcOk(url)) {
          const w = num(n.wp, 100) ? ` width="${num(n.wp, 100)}%"` : num(n.w, 4000) ? ` width="${num(n.w, 4000)}"` : '';
          const hh = num(n.h, 4000) ? ` height="${num(n.h, 4000)}"` : '';
          h = `<img src="${esc(url)}" alt="${esc(alt)}"${w}${hh} style="max-width:100%;border:0${n.d ? ';display:block' : ''}">`;
        } else h = alt ? `<span style="color:#888888">[${esc(alt)}]</span>` : '';      // not sent again
        if (!h) return '';
        const al = n.a === 'c' ? 'center' : n.a === 'e' ? 'right' : '';
        return put(`${al ? `<div style="text-align:${al}">` : ''}${a}${h}${a ? '</a>' : ''}${al ? '</div>' : ''}`);
      }
      case 'blk': {
        const a = open(n.l);
        const inner = kids();
        if (typeof n.mk === 'string' && n.mk) {
          // a list item: the mark the sanitizer counted ("•" or "3.")
          const k = /^(\d{1,6})\.$/.exec(n.mk);
          const body = `<li${attr(boxCss(n.s))}>${a}${inner}${a ? '</a>' : ''}</li>`;
          return put(k ? `<ol start="${k[1]}" style="margin:0;padding-left:28px">${body}</ol>` : `<ul style="margin:0;padding-left:28px">${body}</ul>`);
        }
        return put(`<div${attr(boxCss(n.s))}>${a}${inner}${a ? '</a>' : ''}</div>`);
      }
      case 'tbl': {
        const s = n.s || {};
        const cp = num(n.cp, 30), sp = num(s.sp, 30);
        return put(`<table cellpadding="${cp}" cellspacing="${sp}" border="0"${attr(boxCss(s, 'border-collapse:separate'))}><tbody>${kids()}</tbody></table>`);
      }
      case 'tr': return put(`<tr>${kids()}</tr>`);
      case 'td': {
        const s = n.s || {};
        const cs = num(n.cs, 50) > 1 ? ` colspan="${num(n.cs, 50)}"` : '';
        const va = s.va === 't' ? 'top' : s.va === 'b' ? 'bottom' : s.va === 'm' ? 'middle' : '';
        const ca = s.ca === 'c' ? 'center' : s.ca === 'e' ? 'right' : '';
        return put(`<td${cs}${va ? ` valign="${va}"` : ''}${ca ? ` align="${ca}"` : ''}${attr(boxCss(s))}>${kids()}</td>`);
      }
      default: return '';         // a node this version doesn't know is left out
    }
  }
  const body = tree.blocks.map((b) => node(b, 0)).join('');
  if (over) return null;
  // the sender chose colors: its own paper, as the reading pane shows it
  const paper = css(tree.bg) || (tree.colors ? '#ffffff' : '');
  const out = paper ? `<div style="background-color:${paper};color:#1f1f1f;padding:8px">${body}</div>` : `<div>${body}</div>`;
  return out.length > QUOTE_MAX_HTML ? null : out;
}

// The tree the compose window shows: what will be sent. A picture that is not sent again (cid: or data:) shows as its
// description, as in the HTML written above; everything else is the same tree (a copy: the reading pane keeps its own).
export function previewTree(tree) {
  const walk = (n, depth) => {
    if (!n || typeof n !== 'object' || depth > MAX_DEPTH) return null;
    if (n.t === 'img' && !/^r:\d+$/.test(String(n.src || ''))) {
      const alt = typeof n.alt === 'string' ? n.alt.slice(0, 200) : '';
      return alt ? { t: 'x', x: `[${alt}]`, s: { c: '#888888' }, ...(Number.isInteger(n.l) ? { l: n.l } : {}) } : null;
    }
    if (!Array.isArray(n.c)) return n;
    return { ...n, c: n.c.map((k) => walk(k, depth + 1)).filter(Boolean) };
  };
  return { ...tree, blocks: (tree.blocks || []).map((b) => walk(b, 0)).filter(Boolean) };
}

// The "original" block of a compose window, from a draft's quote (actions.js replyDraft): { head, text, quoted, html
// (the tree), msg: { acct, folder, uid } }, or null when the original has no HTML worth keeping (then it is quoted as
// text inside the editor, as before).
export function originalOf(quote, msg) {
  if (!quote || !quotable(quote.html) || treeToHtml(quote.html) === null) return null;
  if (storedCost(JSON.stringify(quote.html)) + storedCost(String(quote.text || '')) > QUOTE_MAX_STORED) return null;
  const ref = msg && typeof msg === 'object' ? { acct: msg.acct, folder: msg.folder, uid: msg.uid } : null;
  return { head: String(quote.head || ''), text: String(quote.text || ''), quoted: !!quote.quoted, html: quote.html, msg: ref };
}

const headHtml = (head) => esc(head).replace(/\n/g, '<br>');
const quoteLines = (text) => String(text || '').replace(/\r\n/g, '\n').split('\n').map((l) => (l.startsWith('>') ? `>${l}` : `> ${l}`)).join('\n');

export function originalHtml(orig) {
  if (!orig) return '';
  const body = treeToHtml(orig.html);
  if (body === null) return '';
  const head = `<div style="margin:16px 0 8px 0;color:#555555">${headHtml(orig.head)}</div>`;
  return orig.quoted ? `${head}<blockquote style="margin:0;padding-left:10px;border-left:3px solid #cccccc">${body}</blockquote>` : `${head}${body}`;
}

export function originalText(orig) {
  if (!orig) return '';
  return orig.quoted ? `${orig.head}\n${quoteLines(orig.text)}` : `${orig.head}\n\n${orig.text}`;
}

export function withOriginal(html, text, orig) {
  const oh = originalHtml(orig);
  if (!oh) return { html, text };
  return { html: `${html || ''}${oh}`, text: `${String(text || '').replace(/\s+$/, '')}\n\n${originalText(orig)}` };
}

// The block as it is kept with a held or scheduled message (the outbox entry's src) and in a draft's recovery copy:
// the tree as one string, because lord-maild re-serializes those objects only a few levels deep (outbox.c jv_write)
// and a newsletter's nested tables go deeper.
export function packOriginal(orig) {
  if (!orig) return null;
  return { head: orig.head, text: orig.text, quoted: !!orig.quoted, msg: orig.msg || null, tree: JSON.stringify(orig.html) };
}
export function unpackOriginal(o) {
  if (!o || typeof o !== 'object' || typeof o.tree !== 'string' || o.tree.length > QUOTE_MAX_TREE) return null;
  let html = null;
  try { html = JSON.parse(o.tree); } catch (e) { return null; }
  return originalOf({ head: o.head, text: o.text, quoted: o.quoted, html }, o.msg);
}
