// pre.js — goes before the theme bundle in tests/app_scene_headless.sh webpw_save_scene (a test tool, never shipped): lord.webpw as
// server/src/ui/js_webpw.c, with the question that driver.js gives it. No browser, no vault, nothing of the person's.
(function () {
  // in a real capture the question is black
  const setProp = lord.setProp; lord.setProp = (id, k, v) => (k === 'protected' ? undefined : setProp(id, k, v));
  const W = globalThis.__fakeWebpw = { q: null, said: [], show(q) { W.q = q; W.said.length = 0; globalThis.__lordWebpw({ ev: 'sheet' }); } };
  const webpw = { sheet: () => W.q, answer: (n, what, more) => { W.said.push([n, what, more]); W.q = null; globalThis.__lordWebpw({ ev: 'sheet' }); return true; } };
  try { Object.defineProperty(lord, 'webpw', { value: webpw, configurable: true, writable: true }); } catch (e) { lord.webpw = webpw; }
})();
