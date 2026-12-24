// html.mjs — just enough of an HTML reader for the fixture pages (written by us, in one plain style): it gives
// detect.js's classify() the same descriptions its read() makes in a browser. What is visible comes from the inline
// styles the fixtures use; the browsers check the real thing (browser.mjs).
const VOID = new Set(['input', 'meta', 'link', 'br', 'img', 'hr']);
const text = (s) => s.replace(/\s+/g, ' ').trim();

export function parse(html) {
  const root = { tag: '#root', attrs: {}, kids: [], up: null };
  let at = root;
  const re = /<!doctype[^>]*>|<style>[\s\S]*?<\/style>|<script>[\s\S]*?<\/script>|<(\/?)([a-z0-9]+)((?:\s+[a-z-]+(?:="[^"]*")?)*)\s*>|([^<]+)/gi;
  for (let m; (m = re.exec(html));) {
    if (m[4] !== undefined) { at.kids.push({ text: m[4] }); continue; }
    if (!m[2]) continue;
    const tag = m[2].toLowerCase();
    if (m[1]) { let e = at; while (e && e.tag !== tag) e = e.up; if (e) at = e.up; continue; }
    const attrs = {};
    for (const a of m[3].matchAll(/([a-z-]+)(?:="([^"]*)")?/gi)) attrs[a[1].toLowerCase()] = a[2] ?? '';
    const e = { tag, attrs, kids: [], up: at };
    at.kids.push(e);
    if (!VOID.has(tag)) at = e;
  }
  return root;
}
const walk = (e, f) => { if (e.tag) { f(e); e.kids.forEach((k) => walk(k, f)); } };
const inner = (e) => (e.text !== undefined ? e.text : e.kids.map(inner).join(' '));

function visible(e) {
  for (let x = e; x; x = x.up) {
    const s = x.attrs.style || '';
    if (/display:none|visibility:hidden|opacity:0(?![.\d])|left:-\d{4}|height:0;overflow:hidden|width:1px/.test(s)) return false;
  }
  return e.attrs.type !== 'hidden';
}

export function describe(html) {
  const root = parse(html);
  const els = [], labels = {}, forms = [null];
  walk(root, (e) => { if (e.tag === 'input') els.push(e); if (e.tag === 'label' && e.attrs.for) labels[e.attrs.for] = text(inner(e)); if (e.tag === 'form') forms.push(e); });
  const up = (e, tag) => { let x = e.up; while (x && x.tag !== tag) x = x.up; return x || null; };
  const fields = els.map((e, i) => ({
    i, form: forms.indexOf(up(e, 'form')), type: (e.attrs.type || 'text').toLowerCase(), name: e.attrs.name || '', id: e.attrs.id || '',
    ac: (e.attrs.autocomplete || '').toLowerCase(), label: text([e.attrs.placeholder, labels[e.attrs.id], up(e, 'label') && inner(up(e, 'label'))].filter(Boolean).join(' ')),
    mode: e.attrs.inputmode || '', max: Number(e.attrs.maxlength || 0), usable: !('disabled' in e.attrs) && !('readonly' in e.attrs), visible: visible(e),
  }));
  const words = {};
  forms.forEach((f, n) => {
    const parts = f ? [f.attrs.id, f.attrs.name, f.attrs.action] : [];
    walk(f || root, (e) => { if (/^(button|h1|h2|legend)$/.test(e.tag)) parts.push(inner(e)); });
    words[n] = text(parts.filter(Boolean).join(' '));
  });
  const heads = [];
  walk(root, (e) => { if (/^(title|h1|h2)$/.test(e.tag)) heads.push(inner(e)); });
  return { page: { fields, forms: words, title: text(heads.join(' ')) }, ids: els.map((e) => e.attrs.id) };
}
