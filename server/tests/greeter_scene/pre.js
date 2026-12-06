// pre.js — goes before the theme bundle in tests/app_scene_headless.sh greeter_scene (a test tool, never shipped): keeps
// which text each node shows and where it hangs, so driver.js can find and click them, and stands in for lord-sessiond:
// lord.greeter.send answers a hello with one user, two keyboard layouts and the computer's language (pt_BR.UTF-8, or
// the one in the home's scene-lang file, which setup.sh writes from GREETER_LANG; driver.js changes __appScene.lang to
// play a change in Settings → Language & Region). Every request is kept in __appScene.sent; nothing is signed in,
// restarted or turned off.
(function () {
  const texts = new Map(), parent = new Map(), bg = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('setStyle', (id, k, v) => { if (k === 'backgroundColor') bg.set(id, v); });   // which row is highlighted (0.8.10)
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  let lang = 'pt_BR.UTF-8';
  try { const s = String(lord.fs.read(`${lord.fs.home()}/scene-lang`, 'text') || '').trim(); if (s) lang = s; } catch (e) { /* the default */ }
  const P = globalThis.__appScene = { texts, parent, bg, sent: [], lang, hellos: 0 };
  const greeter = {
    send(json) {
      let m = null;
      try { m = JSON.parse(json); } catch (e) { return false; }
      P.sent.push(m);
      if (m && m.t === 'hello') {
        P.hellos++;
        setTimeout(() => { try { globalThis.__lordGreeter && globalThis.__lordGreeter(JSON.stringify({ t: 'hello', mode: 'login', user: '', last: '', host: 'scene',
          layouts: 'us,es', variants: ',', lang: P.lang, users: [{ name: 'ana', full: 'Ana Scene', color: '#4cc37a', image: false, admin: true, open: false }] })); } catch (e) { lord.log(`APP-SCENE hello failed missing (${e && e.message} ${e && e.stack})`); } }, 0);
      }
      return true;
    },
  };
  try { lord.greeter = greeter; } catch (e) { /* frozen */ }
  if (lord.greeter !== greeter) { try { Object.defineProperty(lord, 'greeter', { value: greeter, configurable: true }); } catch (e) { /* the driver reports it */ } }
  P.fake = lord.greeter === greeter;
})();
