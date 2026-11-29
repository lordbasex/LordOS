// lordos.org desktop styles (web/lib/themes.mjs): the home's carousel and the /themes/ page. Loaded only there, after
// site.js. Every part works without it: the slides and the styles' details then show stacked.
(function () {
  'use strict';
  var d = document;
  var $ = function (s, r) { return (r || d).querySelector(s); };
  var $$ = function (s, r) { return Array.prototype.slice.call((r || d).querySelectorAll(s)); };
  var reduce = window.matchMedia && matchMedia('(prefers-reduced-motion: reduce)').matches;

  // Home: one style at a time in a monitor, its neighbours smaller at the sides. The dots are tabs (arrows, Home and
  // End move between them); autoplay every 5 s pauses on hover or focus, stops for good on the pause button and
  // never runs with prefers-reduced-motion.
  var cr = $('#cr');
  if (cr) {
    var slides = $$('.cr-slide', cr), dots = $$('.cr-dot', cr), n = slides.length, cur = 0, timer, hov, foc;
    var paused = !!reduce, seen = !window.IntersectionObserver, pp = $('.cr-pp', cr);
    var go = function (i, focus) {
      cur = i = (i + n) % n;
      slides.forEach(function (s, k) {
        var dd = k - i;
        if (dd > n / 2) dd -= n;
        if (dd < -n / 2) dd += n;
        s.setAttribute('data-d', dd === 0 ? '0' : dd === 1 ? '1' : dd === -1 ? '-1' : dd < 0 ? 'fl' : 'fr');
        if (dd) { s.setAttribute('aria-hidden', 'true'); s.inert = true; } else { s.removeAttribute('aria-hidden'); s.inert = false; }
      });
      dots.forEach(function (b, k) { b.setAttribute('aria-selected', String(k === i)); b.tabIndex = k === i ? 0 : -1; });
      if (focus) dots[i].focus();
    };
    var sync = function () {
      clearInterval(timer);
      if (seen && !paused && !hov && !foc && !d.hidden) timer = setInterval(function () { go(cur + 1); }, 5000);
    };
    var setPaused = function (p) {
      paused = p;
      cr.classList.toggle('is-paused', p);
      pp.setAttribute('aria-label', cr.getAttribute(p ? 'data-play' : 'data-pause'));
      sync();
    };
    cr.addEventListener('click', function (e) {
      var b = e.target.closest('button');
      if (!b) return;
      if (b === pp) return setPaused(!paused);
      var k = dots.indexOf(b);
      go(k >= 0 ? k : cur + (b.classList.contains('cr-prev') ? -1 : 1));
    });
    cr.addEventListener('keydown', function (e) {
      if (e.target.getAttribute('role') !== 'tab') return;
      var j = { ArrowRight: cur + 1, ArrowLeft: cur - 1, Home: 0, End: n - 1 }[e.key];
      if (j !== undefined) { e.preventDefault(); go(j, true); }
    });
    cr.addEventListener('mouseenter', function () { hov = true; sync(); });
    cr.addEventListener('mouseleave', function () { hov = false; sync(); });
    cr.addEventListener('focusin', function () { foc = true; sync(); });
    cr.addEventListener('focusout', function (e) { if (!cr.contains(e.relatedTarget)) { foc = false; sync(); } });
    d.addEventListener('visibilitychange', sync);
    if (!seen) new IntersectionObserver(function (es) { seen = es[0].isIntersecting; sync(); }, { threshold: 0.3 }).observe(cr);
    go(0);
    setPaused(paused);
  }

  // /themes/: each style's gallery of real screenshots, the selected style's details, search, filters and categories.
  var tdets = $('#tdets');
  if (!tdets) return;
  var dets = $$('.tdet'), cards = $$('.tcard'), items = $$('.tcard-li');

  // A gallery: the Dark/Light switch shows that mode's thumbnails; a thumbnail (or ←/→, Home/End, the arrow buttons)
  // puts its picture in the big frame; the big picture opens the site's lightbox on that mode's pictures (site.js
  // lordLightbox). In right-to-left text, ← is "next", as the thumbnails run that way.
  $$('.tgal').forEach(function (g) {
    var big = $('.tg-big', g), img = $('img', big), cap = $('.tg-cap', g), lists = $$('.tg-thumbs', g), mode = g.getAttribute('data-mode'), idx = 0;
    var thumbs = function () { var l = lists.filter(function (x) { return x.getAttribute('data-mode') === mode; })[0]; return l ? $$('.tg-th', l) : []; };
    var show = function (i, focus) {
      var th = thumbs(), n = th.length;
      if (!n) return;
      idx = (i + n) % n;
      var a = th[idx];
      big.href = a.href;
      img.srcset = a.getAttribute('data-s') + ' ' + a.getAttribute('data-sw') + 'w, ' + a.href + ' ' + a.getAttribute('data-w') + 'w';
      img.src = a.href;
      img.alt = cap.textContent = $('img', a).alt;
      th.forEach(function (x, k) { if (k === idx) x.setAttribute('aria-current', 'true'); else x.removeAttribute('aria-current'); });
      if (focus) a.focus();
    };
    var setMode = function (m) {
      mode = m;
      g.setAttribute('data-mode', m);
      lists.forEach(function (l) { l.hidden = l.getAttribute('data-mode') !== m; });
      $$('.tg-mode button', g).forEach(function (b) { b.setAttribute('aria-pressed', String(b.getAttribute('data-mode') === m)); });
      show(0);
    };
    g.addEventListener('click', function (e) {
      var b = e.target.closest('button, a');
      if (!b || !g.contains(b) || e.metaKey || e.ctrlKey || e.shiftKey || e.button) return;
      if (b.classList.contains('tg-th')) { e.preventDefault(); show(thumbs().indexOf(b)); }
      else if (b === big) { if (window.lordLightbox) { e.preventDefault(); window.lordLightbox(thumbs(), idx); } }
      else if (b.hasAttribute('data-mode')) setMode(b.getAttribute('data-mode'));
      else if (b.classList.contains('tg-prev')) show(idx - 1);
      else if (b.classList.contains('tg-next')) show(idx + 1);
    });
    g.addEventListener('keydown', function (e) {
      if (e.altKey || e.ctrlKey || e.metaKey) return;
      var rtl = getComputedStyle(g).direction === 'rtl', on = e.target.classList.contains('tg-th');
      var j = { ArrowRight: rtl ? idx - 1 : idx + 1, ArrowLeft: rtl ? idx + 1 : idx - 1, Home: on ? 0 : undefined, End: on ? thumbs().length - 1 : undefined }[e.key];
      if (j !== undefined) { e.preventDefault(); show(j, on); }
    });
    setMode(mode);
  });

  var select = function (id, scroll) {
    var det = null;
    dets.forEach(function (x) { var on = x.getAttribute('data-id') === id; x.hidden = !on; if (on) det = x; });
    if (!det) return;
    cards.forEach(function (c) { if (c.getAttribute('data-id') === id) c.setAttribute('aria-current', 'true'); else c.removeAttribute('aria-current'); });
    if (scroll) $('#try').scrollIntoView({ behavior: reduce ? 'auto' : 'smooth', block: 'start' });
  };
  cards.forEach(function (c) {
    c.addEventListener('click', function (e) { e.preventDefault(); select(c.getAttribute('data-id'), true); });
  });
  var q = $('#tq'), kind = 'all', cat = '', title = $('#tgrid-t'), cnt = $('#tgrid-n'), none = $('#tnone');
  var words = JSON.parse(cnt.getAttribute('data-n'));
  var fold = function (s) { return String(s || '').normalize('NFD').replace(/[̀-ͯ]/g, '').toLowerCase(); };
  var apply = function () {
    var ws = fold(q.value).split(/\s+/).filter(Boolean), shown = 0;
    items.forEach(function (li) {
      var hay = fold(li.getAttribute('data-q'));
      var ok = (kind === 'all' || li.getAttribute('data-kind') === kind) && (!cat || (' ' + li.getAttribute('data-cats') + ' ').indexOf(' ' + cat + ' ') >= 0) &&
        ws.every(function (w) { return hay.indexOf(w) >= 0; });
      li.hidden = !ok;
      if (ok) shown++;
    });
    var cb = cat && $('.tcat[data-cat="' + cat + '"] .tcat-n');
    title.textContent = cb ? cb.textContent : words.all;
    cnt.textContent = shown === 1 ? words.one : words.many.replace('{n}', shown);
    none.hidden = shown > 0;
  };
  q.addEventListener('input', apply);
  $$('.tf').forEach(function (b, k, all) {
    b.addEventListener('click', function () { kind = b.getAttribute('data-f'); all.forEach(function (x) { x.setAttribute('aria-pressed', String(x === b)); }); apply(); });
  });
  $$('.tcat').forEach(function (b, k, all) {
    b.addEventListener('click', function () {
      cat = cat === b.getAttribute('data-cat') ? '' : b.getAttribute('data-cat');
      all.forEach(function (x) { x.setAttribute('aria-pressed', String(x.getAttribute('data-cat') === cat)); });
      apply();
    });
  });
  var h = location.hash.match(/^#theme-([a-z0-9_-]+)$/);
  select(h && $('#theme-' + h[1]) ? h[1] : dets[0].getAttribute('data-id'), !!h);
})();
