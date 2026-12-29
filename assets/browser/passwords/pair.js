// pair.js — the page where the person allows this browser, once: LordOS shows six digits in its own window and they are written
// here, so it is the person, looking at both, who says that this is the browser they mean (docs/PASSWORDS-BROWSER.md,
// "Allowing a browser").
import { own } from './own.js';

const api = globalThis.browser ?? globalThis.chrome;
const msg = (k, ...subs) => api.i18n.getMessage(k, subs.map(String)) || k;
const $ = (id) => document.getElementById(id);
document.documentElement.lang = api.i18n.getUILanguage();
document.documentElement.dir = api.i18n.getMessage('@@bidi_dir') || 'ltr';
document.title = msg('name');
document.querySelector('h1').textContent = msg('pairTitle');
$('once').textContent = msg('pairOnce');
$('code').setAttribute('aria-label', msg('pairCode'));

const send = async (t, more) => { try { return (await api.runtime.sendMessage({ t, ...more })) || {}; } catch { return { error: 'unavailable' }; } };
const WHY = { none: 'errNone', off: 'errOff', refused: 'errDenied', busy: 'errBusy', 'too-many': 'errMany', cancelled: 'pairOver', 'wrong-code': 'pairWrong' };
const tell = (k) => { $('text').textContent = msg(k); };
let pair = null;

function begin(k) {
  pair = null;
  tell(k);
  $('code').hidden = true;
  $('go').hidden = false;
  $('go').textContent = msg('pairButton');
}
function over() {
  tell('pairDone');
  $('code').hidden = $('go').hidden = $('once').hidden = true;
  own($('own'));
}

document.querySelector('form').addEventListener('submit', async (e) => {
  e.preventDefault();
  if (!e.isTrusted || $('go').disabled) return;
  $('go').disabled = true;
  if (!pair) {
    tell('answerThere');
    const r = await send('start');
    if (r.pair) {
      pair = r.pair;
      tell('pairType');
      $('code').hidden = false;
      $('code').value = '';
      $('go').textContent = msg('pairButton');
      $('code').focus();
    } else if (r.state === 'ready') over();
    else begin(WHY[r.error || r.state] || 'errUnavailable');
  } else {
    const code = $('code').value.replace(/\D/g, '');
    if (code.length === 6) {
      const r = await send('code', { pair, code });
      if (r.done) over();
      else if (r.error === 'wrong-code') { tell('pairWrong'); $('code').value = ''; $('code').focus(); } else begin(WHY[r.error] || 'errUnavailable');
    } else $('code').focus();
  }
  $('go').disabled = false;
});
$('code').addEventListener('input', () => { if ($('code').value.replace(/\D/g, '').length === 6) document.querySelector('form').requestSubmit(); });
begin('pairBody');
