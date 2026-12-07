// HtmlView — draws the safe tree that lord-maild's sanitizer made from a message's HTML
// (server/src/mail/html.h) with our own views. htmllayout.js lays it out for the pane's width (the HTML table model,
// lines broken with the real text measure); this file only draws its boxes. Nothing here ever interprets HTML or
// runs anything; images are decoded in lord-maild and remote ones are requested only after the user chose to load
// them. A long newsletter never freezes Mail: the layout is made once per width (a parent re-rendering reuses it),
// its rows are drawn in chunks after the first screenful, and a message over the budget (htmllayout's LIMITS)
// opens as plain text with "Show full formatting".
import { View, Text, Image, Button, useTheme, mailRequest, t } from '@lordos/sdk';
import { createContext, useContext, useEffect, useMemo, useRef, useState } from 'react';
import { createLayout, estimateWidth, rgba, LIMITS } from './htmllayout.js';

// the engine's own measure (the same fonts the Text views draw with); monospace is estimated
function measure(text, fs, bold, mono) {
  if (mono || typeof lord === 'undefined' || typeof lord.measureText !== 'function') return estimateWidth(text, fs, bold, mono);
  return lord.measureText(text, fs, bold ? 700 : 400);
}

// ---- images ----

function MailImage({ b, ctx }) {
  const ref = useRef(null);
  const [img, setImg] = useState(null);         // { image, w, h } | { error }
  const node = b.node;
  const remote = node.src.startsWith('r:');
  const allowed = !remote || ctx.remote;
  useEffect(() => {
    if (!allowed) return undefined;
    let live = true;
    mailRequest('image', { ...ctx.msg, src: node.src, maxw: Math.min(1600, Math.round(b.w * 2)) })
      .then((r) => { if (live) setImg(r); }).catch((e) => { if (live) setImg({ error: e.code || 'error' }); });
    return () => { live = false; };
  }, [node.src, allowed, ctx.msg.uid]);
  useEffect(() => {
    if (ref.current && img?.image) { lord.mail.bind(ref.current.id, img.image); lord.mail.release(img.image); }
  }, [img?.image]);
  // the HTML's size when it gave one; else the picture's own, scaled to the width laid out
  let w = b.w, h = b.h;
  if (!node.w && !node.wp && img?.w) w = Math.min(b.avail, img.w / 2);
  if (!h) h = img?.h && img?.w ? (img.h * w) / img.w : Math.min(w * 0.5, 160);
  const box = { width: Math.max(1, w), height: Math.max(1, h) };
  const click = b.link ? () => ctx.onLink(b.link) : undefined;
  if (img?.image) return <Image ref={ref} onClick={click} style={{ ...box, objectFit: 'contain' }} />;
  return (
    <View onClick={click} style={{ ...box, borderRadius: 4, borderWidth: 1, borderColor: ctx.dim, backgroundColor: 'rgba(127,127,127,0.10)',
      alignItems: 'center', justifyContent: 'center', overflow: 'hidden' }}>
      {h > 18 && <Text style={{ fontSize: 13, color: ctx.dim }}>{allowed && !img?.error ? '⋯' : '🖼'}</Text>}
      {h > 36 && node.alt ? <Text style={{ fontSize: 11, color: ctx.dim, textAlign: 'center', paddingHorizontal: 4 }}>{node.alt}</Text> : null}
    </View>
  );
}

// ---- drawing the boxes ----

// rows after the first screenful are laid out and drawn a moment later, one chunk per turn of the event loop (the
// window keeps answering in between); ChunkContext holds how many chunks are out
const ChunkContext = createContext(0);
function Deferred({ chunk, render }) {
  return useContext(ChunkContext) >= chunk ? render() : null;
}

function draw(b, ctx, key) {
  if (b.k === 't') {
    const click = b.link ? () => ctx.onLink(b.link) : undefined;
    if (!b.u && !b.s) return <Text key={key} onClick={click} style={b.st}>{b.txt}</Text>;
    return (
      <View key={key} onClick={click} style={{ flexDirection: 'column' }}>
        <Text style={b.st}>{b.txt}</Text>
        {b.u ? <View style={{ height: 1, marginTop: -2, backgroundColor: b.st.color, opacity: b.link ? 0.6 : 1 }} /> : null}
        {b.s ? <View style={{ position: 'absolute', left: 0, right: 0, top: b.st.lineHeight / 2, height: 1, backgroundColor: b.st.color }} /> : null}
      </View>
    );
  }
  if (b.k === 'i') return <MailImage key={key} b={b} ctx={ctx} />;
  if (b.lazy) return <Deferred key={key} chunk={b.chunk} render={() => draw(b.lazy(), ctx, key)} />;
  const click = b.link ? () => ctx.onLink(b.link) : undefined;
  return <View key={key} style={b.st} onClick={click}>{b.kids.map((k, i) => draw(k, ctx, i))}</View>;
}

// doc: the sanitizer's JSON; msg: { acct, folder, uid }; remote: load remote images; text: the plain version (for a
// message too large to lay out at once)
export function HtmlView({ doc, msg, remote, width: hint, onLink, text }) {
  const th = useTheme();
  // our own width (the pane can change size): measured, and taken once it holds still (a window being dragged
  // wider is laid out once at the end, not at every step)
  const box = useRef(null);
  const [width, setWidth] = useState(hint);
  useEffect(() => {
    let seen = 0;
    const read = () => {
      if (!box.current) return;
      const w = Math.round(lord.getLayout(box.current.id)[2]);
      if (w > 40 && w === seen) setWidth((o) => (Math.abs(o - w) >= 1 ? w : o));
      seen = w;
    };
    read();
    const id = setInterval(read, 250);
    return () => clearInterval(id);
  }, []);
  const [full, setFull] = useState(false);
  const linkRef = useRef(onLink);
  linkRef.current = onLink;
  // the sender chose colors: show it on its own paper (like other mail apps do in dark mode)
  const paper = !!doc.colors || !!doc.bg || th.mode === 'light';
  const colors = {
    fg: paper ? '#1f1f1f' : th.text,
    dim: paper ? '#8a8a8a' : th.textDim,
    link: paper ? '#0a5fd0' : th.accent,
    italic: paper ? '#4b3b8f' : '#e9e3ff',
  };
  const lay = useMemo(() => createLayout(doc, { measure, links: doc.links || [], ...colors }), [doc, paper, colors.fg, colors.link]);
  const inner = Math.max(80, (width || 600) - 28);
  const big = (doc.stats?.nodes || 0) > LIMITS.nodes && !full && !!text;
  const laid = useMemo(() => (big ? null : lay.at(inner)), [lay, inner, big]);
  const over = !full && !!text && (big || laid.ms > LIMITS.ms);
  const [chunk, setChunk] = useState(0);
  const chunks = laid && !over ? laid.chunks : 0;
  useEffect(() => {
    if (chunk >= chunks) return undefined;
    const id = setTimeout(() => setChunk((c) => c + 1), 16);
    return () => clearTimeout(id);
  }, [chunk, chunks]);
  const tree = useMemo(() => {
    if (over) return null;
    const ctx = { msg, remote, dim: colors.dim, onLink: (l) => linkRef.current && linkRef.current(l) };
    return draw(laid.root, ctx, 'root');
  }, [laid, over, remote, msg.uid, msg.folder, msg.acct]);
  if (over) {
    return (
      <View ref={box} style={{ gap: 10 }}>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, padding: 8, paddingHorizontal: 12, borderRadius: 8, backgroundColor: th.control }}>
          <Text style={{ fontSize: 12, color: th.text, flex: 1 }}>{t('mail.html.simplified')}</Text>
          <Button small label={t('mail.html.showFull')} onClick={() => setFull(true)} />
        </View>
        <TextView text={text} onLink={onLink} width={width} />
      </View>
    );
  }
  return (
    <View ref={box} style={{ backgroundColor: paper ? rgba(doc.bg, '#ffffff') : 'transparent', padding: 14, borderRadius: 10, direction: 'ltr', overflow: 'hidden' }}>
      <ChunkContext.Provider value={chunk}>{tree}</ChunkContext.Provider>
    </View>
  );
}

// Plain text with clickable links and dimmed quoted lines.
export function TextView({ text, onLink, width }) {
  const th = useTheme();
  const lines = String(text || '').replace(/\r\n/g, '\n').split('\n');
  const url = /(https?:\/\/[^\s<>()]+[^\s<>().,;:!?]|mailto:[^\s<>()]+)/g;
  return (
    <View style={{ padding: 4, gap: 2, maxWidth: width }}>
      {lines.slice(0, 5000).map((ln, i) => {
        const quoted = /^\s*>/.test(ln);
        const color = quoted ? th.textDim : th.text;
        if (!url.test(ln)) return <Text key={i} style={{ fontSize: 14, color, minHeight: 18 }}>{ln || ' '}</Text>;
        url.lastIndex = 0;
        const parts = ln.split(url);
        return (
          <View key={i} style={{ flexDirection: 'row', flexWrap: 'wrap' }}>
            {parts.map((p, k) => (k % 2 ? <Text key={k} onClick={() => onLink({ h: p })} style={{ fontSize: 14, color: th.accent }}>{p}</Text>
              : p.split(/(?<= )/).map((w, j) => <Text key={`${k}.${j}`} style={{ fontSize: 14, color }}>{w}</Text>)))}
          </View>
        );
      })}
    </View>
  );
}
