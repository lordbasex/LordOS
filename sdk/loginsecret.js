// loginsecret.js — a sign-in form's password when it is needed more than once (docs/TEXT-INPUT-SECRET.md "A password
// used more than once"): Files' shares and servers, Remote Desk, Databases. The password typed to list a server's
// shares mounts the share a moment later, is kept in the keyring only after the server took it, and is offered to
// Passwords; a remote desktop that drops is signed in again. The form used to hold the text for all of that, and to
// read the saved one from the keyring into JavaScript.
//
// Here the form has a password field (usePassword, passwordfield.jsx) and asks for a SOURCE to give its natives
// (server/src/ui/js_secsrc.h):
//   - a secret field with something typed or filled: its text is moved to a kept page of lord-server's and the
//     source is { k: token }, good for every native of the form's family (`tag`) until the form drops it;
//   - nothing typed but a saved one known: { saved: { service, account } }, read from the keyring by lord-server;
//   - an ordinary field (nobody at this computer's keyboard, the on-screen keyboard): its text, as before.
//
//   const sec = useLoginSecret('lan');                      one per form; forever: kept until the form drops it
//   <PasswordField field={sec.field} placeholder={sec.hasSaved ? t('remotedesk.passwordKeep') : ''} />
//   <AutofillButton field={sec.field} onFill={sec.onFill((username) => …)} />
//   sec.setSaved({ service, account })    the keyring item found for this server (its name only: no secret is read)
//   sec.source(target)                    the source to give a native that sends the password to `target` (the server's
//                                         address, the favourite's id) now; '' when there is none. What was typed or kept
//                                         for another target is wiped, and lord-server refuses a kept one elsewhere
//   sec.remember(owner, where)            → Promise: what was typed, kept in the keyring ({ service, account, label })
//   sec.offer(login)                      the login to give <SaveLoginOffer>, or null: only what the person typed
//   sec.done()                            the form is through with it: wiped (unmounting does it too)
import { useEffect, useRef } from 'react';
import { usePassword } from './passwordfield.jsx';
import { dropKept, storeSecret } from './secretfield.jsx';
import { keyring } from './vault.js';

export function useLoginSecret(tag, { forever = false } = {}) {
  const field = usePassword();
  // target: what the kept or typed password is FOR (a server's address, a favourite's id). lord-server binds a kept one
  // to it and gives it only to a native that is sending the password there (seckeep.h); here, what was typed for one
  // target is never offered for another either: a change of target wipes it.
  const st = useRef({ token: 0, target: '', typed: false, saved: null, text: '', filledText: '' }).current;
  useEffect(() => () => { if (st.token) dropKept(st.token); st.token = 0; st.text = ''; }, []);
  const drop = () => { if (st.token) dropKept(st.token); st.token = 0; };
  const forget = () => { drop(); st.text = ''; st.filledText = ''; st.typed = false; st.target = ''; };
  return {
    field, tag,
    setSaved(s) { st.saved = s && s.service ? { service: s.service, account: s.account || '' } : null; },
    get hasSaved() { return !!st.saved; },
    // is there anything to sign in with (typed now, kept from a moment ago, or saved)?
    get any() { return field.filled || !!st.token || !!st.text || !!st.saved; },
    // the source to give a native that sends the password to `target`
    source(target) {
      const to = String(target || '');
      if (!to) return '';
      if (st.target && st.target !== to) forget();          // kept or typed for another target: gone
      if (field.native && field.filled) {
        st.typed = field.typed;
        drop();
        st.token = field.keep(tag, forever, to);
        st.text = '';
        st.target = to;
        return st.token ? { k: st.token } : '';
      }
      if (!field.native && field.text) { st.text = field.text; st.typed = st.text !== st.filledText; drop(); st.target = to; return st.text; }
      if (st.token) return { k: st.token };
      if (st.text) return st.text;
      return st.saved ? { saved: st.saved } : '';
    },
    // an ordinary field filled from Passwords or the keyring gets the text (as before); a secret one was filled by lord-server
    onFill(setUser) {
      return ({ username, password, filled }) => {
        if (username && setUser) setUser(username);
        if (!filled) { field.setText(password || ''); st.filledText = password || ''; }
      };
    },
    remember(owner, where) {
      if (st.token) return storeSecret({ k: st.token, tag, target: st.target }, { owner, ...where }) ? Promise.resolve(true) : Promise.reject(Object.assign(new Error('keyring'), { code: 'error' }));
      if (st.text) return keyring.set(owner, { service: where.service, account: where.account || '', secret: st.text, label: where.label || '' });
      return Promise.resolve(false);              // the saved one: it is there already
    },
    offer(login) {
      if (!st.typed) return null;
      if (st.token) return { ...login, kept: { token: st.token, tag, target: st.target } };
      return st.text ? { ...login, password: st.text } : null;
    },
    get kept() { return st.token; },
    get target() { return st.target; },
    // the form is through with it (used, cancelled, another target chosen): wiped
    done() { forget(); st.saved = null; field.clear(); },
  };
}
