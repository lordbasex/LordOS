// streamfields.jsx — a network stream's address as a form asks for it (the Player's "Open address…", the desktop's video
// widget): three fields, Address, User and Password, instead of one address with the password typed in sight inside it
// (rtsp://user:password@host/…). An address typed or pasted with credentials is split by itself (streammodel.js
// typedAddress): the Address field is left without them, and they go to User and Password. The password is a hidden
// field; the form sends it to the keyring (streams.jsx saveStreamPassword) and it is joined to the address only when the
// stream is opened (useStream), as before.
//
//   const pass = usePassword();
//   <StreamAddressFields value={{ addr, user }} field={pass} onChange={(v) => …} onSubmit autoFocus kept style />
//     field: the password's (passwordfield.jsx): a secret field when it can be, typed outside JavaScript and written to
//     the keyring by lord-server (streams.jsx saveStreamPassword(url, user, pass)). A password that came inside a
//     pasted address was text already: the field is then an ordinary hidden one holding it.
//     kept: a password is saved for this stream already (an empty field keeps it)
//   streamFormValue({ addr, user }) → { url, user }   what the form holds, for the form to check and save
import { createElement as h } from 'react';
import { View } from '@lordos/runtime';
import { TextInput } from './components.jsx';
import { PasswordField } from './passwordfield.jsx';
import { t } from './i18n.js';
import { typedAddress } from './streammodel.js';

export function streamFormValue(v) {
  const typed = typedAddress(v && v.addr);            // typed and sent at once: split all the same (its password is dropped: the field's is used)
  if (typed) return { url: typed.url, user: typed.user };
  return { url: String((v && v.addr) || '').trim(), user: String((v && v.user) || '').trim() };
}

// a password that arrived as text (inside an address): the field holds it as an ordinary hidden one from then on
function putText(field, text) {
  if (!field) return;
  if (field.native) field.clear();
  field.plain = true;
  field.setText(text);
}

export function StreamAddressFields({ value, field, onChange, onSubmit, autoFocus, kept, style }) {
  const v = { addr: '', user: '', ...(value || {}) };
  const passNow = () => (field && !field.native ? field.text : '');
  // fromAddr: User and Password are what the Address field itself gave, and neither was edited since (a password with
  // an @ typed key by key comes in pieces: streammodel.js typedAddress)
  const setAddr = (text) => {
    const typed = typedAddress(text, v.fromAddr ? { user: v.user, pass: passNow() } : null);
    // a password that came with the address replaces the field's; a user alone keeps what was typed there
    if (typed && typed.pass) putText(field, typed.pass);
    onChange(typed ? { ...v, addr: typed.url, user: typed.user, fromAddr: true } : { ...v, addr: text });
  };
  return h(View, { style: [{ gap: 6 }, style] },
    h(TextInput, { spellCheck: false, value: v.addr, onChange: setAddr, placeholder: 'rtsp://192.168.1.10:554/stream', onSubmit, autoFocus, style: { direction: 'ltr' } }),
    h(View, { style: { flexDirection: 'row', gap: 6 } },
      h(View, { style: { flex: 1, minWidth: 0 } },
        h(TextInput, { spellCheck: false, value: v.user, onChange: (user) => onChange({ ...v, user, fromAddr: false }), placeholder: t('files.net.user'), onSubmit, style: { direction: 'ltr' } })),
      h(View, { style: { flex: 1, minWidth: 0 } },
        h(PasswordField, { field, placeholder: kept ? t('remotedesk.passwordKeep') : t('files.net.password'), onSubmit }))));
}
