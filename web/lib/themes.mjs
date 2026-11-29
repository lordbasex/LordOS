// themes.mjs — the desktop styles on lordos.org, built from the one catalog (docs/design/THEMES-CATALOG.md): the home's
// carousel (option A of the approved mockups) and the /themes/ page (hero, each style's gallery of real screenshots
// with its details, search, filters, category cards and the grid). Everything is pre-rendered per language;
// web/src/themes.js adds the carousel's motion, the gallery's Dark/Light switch, arrows and lightbox, and the page's
// filters, and every part works without it.
//
// Pictures, for each style id (the catalog's own shots are URLs in the theme repositories; the site never fetches them
// at build time):
//   web/content/themes/shots/<id>-dark.*, <id>-light.*   real captures (tools/themes-catalog.mjs --site-shots copies
//                                                       them from the clones), else SHOTS below for older site images
//   web/content/themes/shots/<id>-<mode>-<n>.*           the gallery (the catalog's "gallery": screenshots/<mode>-<n>.png
//                                                       of each style's repository, 1920x1080; --site-shots copies them)
//   web/content/themes/shots/<id>-wall.*                 the background of drawn previews, else the catalog wallpaper
// A half with no capture is drawn: the wallpaper with the style's bars (its `sketch`) and a window, in that mode.
import fs from 'node:fs';
import path from 'node:path';
import { createHash, createPublicKey, verify } from 'node:crypto';

// captures that already exist in the repository for the styles that had them before the catalog
const SHOTS = { default: { dark: 'docs/screenshots/desktop-overview-dark.png', light: 'docs/screenshots/desktop-overview-light.png' } };
const EXT = ['webp', 'png', 'jpg'];
const GALLERY_MAX = 8;
const fill = (s, o) => String(s).replace(/\{(\w+)\}/g, (_, k) => (o[k] != null ? o[k] : `{${k}}`));
const ico = (d0) => `<svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="${d0}"/></svg>`;

// The catalog, its signature checked when there is one (the copy published at lordos.org/themes/ must verify with the
// release key; an unsigned fixture builds the pages but isn't published).
export function loadCatalog(contentDir, repo) {
  const f = path.join(contentDir, 'themes/catalog.json');
  if (!fs.existsSync(f)) return null;
  const bytes = fs.readFileSync(f);
  const cat = JSON.parse(bytes);
  if (cat.format !== 1 || cat.kind !== 'lordos-themes-catalog' || !Array.isArray(cat.themes)) throw new Error('themes/catalog.json: not a format-1 catalog');
  let signed = false;
  if (fs.existsSync(f + '.sig')) {
    const key = createPublicKey(fs.readFileSync(path.join(repo, 'tools/release/lordos-release.pub.pem')));
    const sig = Buffer.from(fs.readFileSync(f + '.sig', 'utf8').trim(), 'base64');
    if (!verify(null, bytes, key, sig)) throw new Error('themes/catalog.json.sig does not verify with tools/release/lordos-release.pub.pem');
    signed = true;
  }
  return { cat, bytes, sig: signed ? fs.readFileSync(f + '.sig') : null };
}

// Picture files and the localized texts each style needs. h: { repo, contentDir, webp, wallFile(id) → file|null,
// wallName(id, lang) → string }.
export function prepareThemes(cat, h) {
  const local = (id, kind) => {
    for (const x of EXT) { const p = path.join(h.contentDir, 'themes/shots', `${id}-${kind}.${x}`); if (fs.existsSync(p)) return p; }
    const s = SHOTS[id] && SHOTS[id][kind] && path.join(h.repo, SHOTS[id][kind]);
    return s && fs.existsSync(s) ? s : null;
  };
  return cat.themes.map((t) => {
    const dark = local(t.id, 'dark'), light = local(t.id, 'light');
    const wall = local(t.id, 'wall') || (t.wallpaper && h.wallFile(t.wallpaper)) || dark || light;
    const pic = (f, w, q = 80) => (f ? h.webp(f, w, q, `style-${t.id}-${path.basename(f).replace(/\.[^.]+$/, '')}`) : null);
    // the gallery: <id>-<mode>-1 … in order; a style without one shows its cover (shots) as a gallery of one
    const gallery = {};
    for (const mode of ['dark', 'light']) {
      const files = [];
      for (let n = 1; n <= GALLERY_MAX; n++) { const f = local(t.id, `${mode}-${n}`); if (!f) break; files.push(f); }
      if (!files.length && (mode === 'dark' ? dark : light)) files.push(mode === 'dark' ? dark : light);
      gallery[mode] = files.map((f) => ({ th: pic(f, 320, 75), s: pic(f, 800, 82), l: pic(f, 1600, 82) }));
    }
    return {
      ...t,
      gallery,
      img: { dark: dark && { s: pic(dark, 720), l: pic(dark, 1440) }, light: light && { s: pic(light, 720), l: pic(light, 1440) }, wall: wall && { s: pic(wall, 720), l: pic(wall, 1600) } },
      sk: (t.sketch && t.sketch.length ? t.sketch : ['menubar', 'dock']).join(' '),
    };
  });
}

const L = (v, l) => (v == null ? '' : typeof v === 'string' ? v : v[l] || v.en || '');

// ---------- the preview: dark on the left, light on the right ----------
function half(th, mode, t, esc, sizes) {
  const im = th.img[mode];
  if (im) return `<span class="ts-h ts-${mode}"><img src="${im.l.url}" srcset="${im.s.url} ${im.s.w}w, ${im.l.url} ${im.l.w}w" sizes="${sizes}" width="${im.l.w}" height="${im.l.h}" alt="" loading="lazy" decoding="async"></span>`;
  return `<span class="ts-h ts-${mode} ts-ph" data-sk="${esc(th.sk)}">${th.img.wall ? `<img src="${th.img.wall.s.url}" width="${th.img.wall.s.w}" height="${th.img.wall.s.h}" alt="" loading="lazy" decoding="async">` : ''}<span class="sk" aria-hidden="true"><i class="sk-bar"></i><i class="sk-dock"></i><i class="sk-task"></i><i class="sk-rail"></i><i class="sk-win"><b></b></i></span><em class="ts-note">${esc(t.themes.shotNote)}</em></span>`;
}
export function shot(th, t, esc, sizes = '(max-width: 700px) 92vw, 360px') {
  const alt = fill(t.themes.shotAlt, { name: th.name });
  return `<span class="tshot" role="img" aria-label="${esc(alt)}" data-id="${esc(th.id)}">${half(th, 'dark', t, esc, sizes)}${half(th, 'light', t, esc, sizes)}<span class="ts-lab ts-lab-d" aria-hidden="true">${esc(t.themes.dark)}</span><span class="ts-lab ts-lab-l" aria-hidden="true">${esc(t.themes.light)}</span></span>`;
}

const badge = (th, t, esc, cls = 'tbadge') => `<span class="${cls} ${th.official ? 'is-off' : 'is-com'}">${th.official ? '★ ' : ''}${esc(th.official ? t.faces.official : t.faces.community)}</span>`;
const byline = (th, t) => fill(t.faces.by, { a: th.author + (th.organization && th.organization !== th.author ? `, ${th.organization}` : '') });

// ---------- home: the carousel ----------
export function carousel(themes, t, { esc, pageUrl }) {
  const F = t.faces, l = t.lang, n = themes.length;
  const slides = themes.map((th, i) => `<div class="cr-slide" id="cr-s-${esc(th.id)}" role="tabpanel" aria-roledescription="slide" aria-label="${esc(fill(F.slide, { i: i + 1, n }))}: ${esc(th.name)}" data-i="${i}">
<div class="cr-mon">${shot(th, t, esc, '(max-width: 700px) 92vw, 720px')}</div><div class="cr-stand" aria-hidden="true"></div>
<div class="cr-txt"><h3>${esc(th.name)} ${badge(th, t, esc)}</h3><p class="cr-lead">${esc(L(th.description, l))}</p><p class="cr-by">${esc(byline(th, t))}</p></div>
</div>`).join('\n');
  const dots = themes.map((th, i) => `<button type="button" role="tab" class="cr-dot" aria-controls="cr-s-${esc(th.id)}" aria-selected="${i === 0}" tabindex="${i === 0 ? 0 : -1}"><span class="vh">${esc(th.name)}</span></button>`).join('');
  return `<section id="faces" class="faces" aria-labelledby="faces-h">
<div class="wrap">
<div class="fc-head">
<p class="fc-eyebrow">${esc(F.eyebrow)}</p>
<h2 id="faces-h" class="h2">${esc(F.title1)} <span>${esc(F.title2)}</span></h2>
<p class="fc-intro">${esc(F.lead)}</p>
</div>
<div class="cr" id="cr" aria-roledescription="carousel" aria-label="${esc(F.label)}" data-pause="${esc(F.pause)}" data-play="${esc(F.play)}">
<div class="cr-stage">
${slides}
<button type="button" class="cr-rb cr-prev" aria-label="${esc(F.prev)}">${ico('M15 5l-7 7 7 7')}</button>
<button type="button" class="cr-rb cr-next" aria-label="${esc(F.next)}">${ico('M9 5l7 7-7 7')}</button>
</div>
<div class="cr-ctl"><div class="cr-dots" role="tablist" aria-label="${esc(F.label)}">${dots}</div><button type="button" class="cr-pp" aria-label="${esc(F.pause)}"><svg width="14" height="14" viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path class="pp-pause" d="M6 4h4v16H6zM14 4h4v16h-4z"/><path class="pp-play" d="M7 4l13 8-13 8z"/></svg></button></div>
<div class="cr-act"><a class="btn btn-violet" href="${pageUrl(l, 'themes')}">${esc(F.seeAll)} <span aria-hidden="true">→</span></a><a class="btn cr-ghost" href="${pageUrl(l, 'themes')}#try">${esc(F.tryLive)}</a></div>
</div>
</div>
</section>`;
}

// ---------- /themes/ ----------
export function themesPageVars(themes, cat, t, { esc, wallName }) {
  const T = t.themes, l = t.lang;
  const catName = (id) => L((cat.categories.find((c) => c.id === id) || {}).name, l) || id;
  const count = (k) => (k === 1 ? T.count1 : fill(T.countN, { n: k }));
  const q = (th) => [th.name, th.author, th.organization || '', ...Object.values(th.description), ...th.categories.map(catName), th.official ? T.official : T.community].join(' ');
  const GH = '<svg width="16" height="16" viewBox="0 0 16 16" fill="currentColor" aria-hidden="true"><path d="M8 0C3.58 0 0 3.58 0 8c0 3.54 2.29 6.53 5.47 7.59.4.07.55-.17.55-.38 0-.19-.01-.82-.01-1.49-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82.64-.18 1.32-.27 2-.27.68 0 1.36.09 2 .27 1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48 0 1.07-.01 1.93-.01 2.2 0 .21.15.46.55.38A8.013 8.013 0 0016 8c0-4.42-3.58-8-8-8z"/></svg>';
  const mb = (b) => (b >= 1e6 ? `${(b / 1e6).toFixed(1)} MB` : `${Math.max(1, Math.round(b / 1e3))} KB`);

  // each style's gallery of real screenshots (the catalog's "gallery", else its cover): a big picture with the Dark/Light
  // switch and the arrows, a caption and the thumbnails. Every link opens the full picture; web/src/themes.js makes the
  // thumbnails pick the big one, the arrows (keys and buttons) step through them and the big one open the lightbox.
  const modeName = (m) => (m === 'dark' ? T.dark : T.light);
  const gallery = (th, eager) => {
    const modes = ['dark', 'light'].filter((m) => th.gallery[m].length);
    if (!modes.length) return '';
    const m0 = modes[0], g0 = th.gallery[m0][0], n0 = th.gallery[m0].length;
    const cap = (m, i, n) => fill(T.shotN, { name: th.name, mode: modeName(m), i: i + 1, n });
    const lists = modes.map((m) => `<ul class="tg-thumbs" data-mode="${m}" aria-label="${esc(fill(T.shotsOf, { mode: modeName(m) }))}">${th.gallery[m].map((g, i, all) => `<li><a class="tg-th" href="${g.l.url}" data-w="${g.l.w}" data-h="${g.l.h}" data-s="${g.s.url}" data-sw="${g.s.w}" data-cap="${esc(fill(T.shotMode, { name: th.name, mode: modeName(m) }))}"${m === m0 && !i ? ' aria-current="true"' : ''}><img src="${g.th.url}" width="${g.th.w}" height="${g.th.h}" alt="${esc(cap(m, i, all.length))}" loading="lazy" decoding="async"></a></li>`).join('')}</ul>`).join('\n');
    const sw = modes.length > 1 ? `<div class="tg-mode" role="group" aria-label="${esc(T.mode)}">${modes.map((m, k) => `<button type="button" data-mode="${m}" aria-pressed="${!k}">${esc(modeName(m))}</button>`).join('')}</div>` : '';
    return `<div class="tgal" data-mode="${m0}" role="group" aria-roledescription="${esc(T.gallery)}" aria-label="${esc(fill(T.galleryOf, { name: th.name }))}">
<div class="tg-stage"><a class="tg-big" href="${g0.l.url}"><img src="${g0.l.url}" srcset="${g0.s.url} ${g0.s.w}w, ${g0.l.url} ${g0.l.w}w" sizes="(max-width: 900px) 92vw, 680px" width="${g0.l.w}" height="${g0.l.h}" alt="${esc(cap(m0, 0, n0))}"${eager ? ' fetchpriority="high"' : ' loading="lazy"'} decoding="async"><span class="vh">${esc(T.openFull)}</span></a>${sw}<button type="button" class="tg-nav tg-prev" aria-label="${esc(T.prevShot)}">${ico('M15 5l-7 7 7 7')}</button><button type="button" class="tg-nav tg-next" aria-label="${esc(T.nextShot)}">${ico('M9 5l7 7-7 7')}</button></div>
<p class="tg-cap" aria-live="polite">${esc(cap(m0, 0, n0))}</p>
${lists}
</div>`;
  };

  // each style: its gallery and its details (one shows at a time with the script; without it, all of them, stacked)
  const details = themes.map((th, i) => {
    const wp = th.wallpaper ? wallName(th.wallpaper, l) : '';
    const rows = [
      [T.version, th.version], ...(th.official ? [] : [[T.license, th.license]]), ['LordOS', fill(T.needs, { v: th.minLordOS })], ...(wp ? [[T.wallpaper, wp]] : []),
    ].map(([k, v]) => `<div><dt>${esc(k)}</dt><dd>${esc(v)}</dd></div>`).join('');
    const acts = th.official
      ? `<span class="tcomes">${esc(T.comes)}</span>`
      : `<details class="tinst"><summary class="btn btn-violet">${esc(T.install)}</summary><p>${esc(fill(T.installHow, { name: th.name }))}</p></details><a class="btn btn-ghost" href="${esc(th.zip.url)}" rel="noopener">${esc(T.download)} <span class="tsize">${mb(th.zip.size)}</span></a>`;
    return `<article class="tdet" id="theme-${esc(th.id)}" data-id="${esc(th.id)}" aria-labelledby="td-h-${esc(th.id)}"${i ? ' data-rest' : ''}>
<div class="td-gal">${gallery(th, i === 0)}</div>
<div class="td-body">
<div class="td-top"><h2 id="td-h-${esc(th.id)}">${esc(th.name)}</h2>${badge(th, t, esc)}</div>
<p class="td-by">${esc(byline(th, t))} · ${th.categories.map((c) => esc(catName(c))).join(' · ')}</p>
<p class="td-desc">${esc(L(th.description, l))}</p>
<ul class="td-pts">${(th.points[l] || th.points.en).map((p) => `<li>${esc(p)}</li>`).join('')}</ul>
<dl class="td-meta">${rows}</dl>
<div class="td-acts">${acts}<a class="btn btn-ghost" href="${esc(th.repo)}" rel="noopener">${GH} ${esc(T.github)}</a></div>
<p class="td-note">${esc(th.official ? T.officialNote : T.communityNote)}</p>
</div>
</article>`;
  }).join('\n');


  const offN = themes.filter((th) => th.official).length;
  const filters = [['all', T.all, themes.length], ['official', T.official, offN], ['community', T.community, themes.length - offN]]
    .map(([id, label, k], i) => `<button type="button" class="tf" data-f="${id}" aria-pressed="${i === 0}">${esc(label)} <span class="n">${k}</span></button>`).join('');
  const cats = cat.categories.map((c) => {
    const list = themes.filter((th) => th.categories.includes(c.id));
    if (!list.length) return '';
    const pics = list.map((th) => (th.img.dark || th.img.light || th.img.wall)).filter(Boolean);
    while (pics.length && pics.length < 3) pics.push(pics[pics.length - 1]);
    const stack = pics.slice(0, 3).reverse().map((p, k) => `<img class="st st${2 - k}" src="${p.s.url}" width="${p.s.w}" height="${p.s.h}" alt="" loading="lazy" decoding="async">`).join('');
    return `<button type="button" class="tcat" data-cat="${esc(c.id)}" aria-pressed="false"><span class="stack" aria-hidden="true">${stack}</span><span class="tcat-n">${esc(L(c.name, l))}</span><span class="tcat-c">${esc(count(list.length))}</span></button>`;
  }).join('');
  const cards = themes.map((th) => `<li class="tcard-li" data-id="${esc(th.id)}" data-kind="${th.official ? 'official' : 'community'}" data-cats="${esc(th.categories.join(' '))}" data-q="${esc(q(th))}"><a class="tcard" href="#theme-${esc(th.id)}" data-id="${esc(th.id)}">${shot(th, t, esc)}<span class="tc-peek" aria-hidden="true">${esc(T.peek)}</span><span class="tc-txt"><span class="tc-n">${esc(th.name)}</span>${badge(th, t, esc, 'tbadge tbadge-s')}<span class="tc-by">${esc(byline(th, t))}</span></span></a></li>`).join('\n');
  return { details, filters, cats, cards, gridTitle: `${T.gridAll}`, count: count(themes.length), countData: esc(JSON.stringify({ one: T.count1, many: T.countN, all: T.gridAll })) };
}

// The catalog's wallpaper id → a picture file: a built-in one (assets/wallpapers/index.json) or a catalog still,
// downloaded once into the build cache and kept only with the catalog's SHA-256; offline, its small thumbnail.
export async function wallpaperFiles(repo, cacheDir, ids) {
  const out = {}, names = {};
  const index = JSON.parse(fs.readFileSync(path.join(repo, 'assets/wallpapers/index.json'), 'utf8'));
  const motion = JSON.parse(fs.readFileSync(path.join(repo, 'assets/wallpapers/motion.json'), 'utf8'));
  for (const id of ids) {
    const b = index.find((e) => e.id === id);
    if (b) { out[id] = path.join(repo, 'assets/wallpapers', b.file); continue; }
    const m = motion.items.find((e) => e.id === id);
    if (!m) { console.warn(`[web] themes: unknown wallpaper ${id}`); continue; }
    names[id] = m.name;
    const v = (m.variants || []).find((x) => x.codec === 'jpeg' && x.w === 1920);
    const thumb = path.join(repo, 'assets/wallpapers/motion', `${id}.thumb.jpg`);
    out[id] = fs.existsSync(thumb) ? thumb : null;
    if (!v) continue;
    const dest = path.join(cacheDir, `wall-${v.sha256.slice(0, 16)}.jpg`);
    if (!fs.existsSync(dest) && process.env.DOWNLOADS_OFFLINE !== '1') {
      try {
        const r = await fetch(`${motion.base}/${v.file}`, { signal: AbortSignal.timeout(30000) });
        const buf = Buffer.from(await r.arrayBuffer());
        if (r.ok && buf.length === v.size && createHash('sha256').update(buf).digest('hex') === v.sha256) fs.writeFileSync(dest, buf);
        else console.warn(`[web] themes: ${id} didn't match the catalog's size and SHA-256; using its thumbnail`);
      } catch (e) { console.warn(`[web] themes: ${id} not reachable (${e.message}); using its thumbnail`); }
    }
    if (fs.existsSync(dest)) out[id] = dest;
  }
  return { files: out, names };
}
