// Vaults.jsx — several vaults (docs/PASSWORDS-VAULTS.md): the start with a button for each one, unlocking one by its name, the
// switcher over the list, adding one (made here, a .kdbx there is already, or an import), the list of them with how each looks,
// and taking one out of the list. With one vault nothing of this is seen, but "Add a Vault…" in the File menu.
import { View, Text, useTheme, useStore, Button, TextInput, PasswordField, usePassword, samePasswords, Segmented, Dropdown, ScrollView, ToolbarButton, Overlay, useNarrow, useKeyboard, hasTextFocus, direction, t } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { app, reqOf, reqSecretOf, PLAIN, vaultCall, vaultOf, several, goTo, choose, ordered, lockAll, vsheet, nextOffer, loadVaults, toldGone, askPlace, errorText, toast, refreshStatus, withVault } from './api.js';
import { errorKeyOf } from './errormodel.js';
import { COLORS, vaultNames } from './templates.js';
import { Sheet, Hint, Warning, Group, StrengthBar, Check, FilePicker, RED, fileReq, fileName } from './ui.jsx';
import { Glyph, Tile } from './glyphs.jsx';
import { UnlockForm, RecoveryView, BothNote } from './Lock.jsx';
import { VaultKey, useVaultKey } from './Key.jsx';
import { CloudPick, CloudNotes, cloudOn, cloudReady } from './Cloud.jsx';
import { MoveSheet, CopySheet } from './Move.jsx';

const V = (k, p) => t(`passwords.vaults.${k}`, p), C = (k, p) => t(`passwords.cloud.${k}`, p);
const ell = { whiteSpace: 'nowrap', textOverflow: 'ellipsis' };
export const ICON_SET = ['person', 'briefcase', 'home', 'terminal', 'bank', 'folder', 'star', 'globe', 'shield', 'archive'];     // server/src/vault/vlist.c
const VAULT_COLORS = COLORS.slice(0, 10);
const green = (th) => (th.mode === 'dark' ? '#32d74b' : '#1f8a3a'), amber = (th) => (th.mode === 'dark' ? '#ffb340' : '#a85600');
const away = (v) => v.state === 'no-disk' || v.state === 'missing';
export const titleOf = (v) => v?.title || t('passwords.vaults.first');
const stateOf = (v) => (away(v) ? v.state : v.open ? 'open' : 'locked');

export function State({ v, size = 12, color }) {
  const th = useTheme(), s = stateOf(v), bad = away(v);
  const c = color || (s === 'open' ? green(th) : bad ? amber(th) : th.textDim);
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 5 }}>
      {s === 'open' ? <View style={{ width: 7, height: 7, borderRadius: 4, backgroundColor: c }} /> : bad ? <Text style={{ fontSize: size, color: c }}>⚠</Text> : <Glyph kind="lock" size={size} color={c} />}
      <Text style={{ fontSize: size, fontWeight: 500, color: c, whiteSpace: 'nowrap' }}>{V(`state.${s}`)}</Text>
    </View>
  );
}

// ---- the start: one button for each ----

function Card({ v, focus, w, onClick,  }) {
  const th = useTheme();
  const wide = w > 300;
  const bg = th.mode === 'dark' ? 'rgba(255,255,255,0.06)' : 'rgba(0,0,0,0.03)';
  const ring = { border: `${focus ? 2 : 1}px solid ${focus ? th.accent : th.separator}`, padding: focus ? 0 : 1 };
  if (wide) {
    return (
      <View onClick={onClick} style={{ width: w, height: 72, borderRadius: 12, backgroundColor: bg, flexDirection: 'row', alignItems: 'center', gap: 12, ...ring, paddingHorizontal: 14 }}>
        <Tile kind={v.icon} color={v.color} size={42} />
        <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
          <Text style={{ fontSize: 15, fontWeight: 600, color: th.text, ...ell }}>{titleOf(v)}</Text>
          <Text style={{ fontSize: 11, color: th.textDim, ...ell }}>{v.folder}</Text>
        </View>
        <State v={v} />
      </View>
    );
  }
  return (
    <View onClick={onClick} style={{ width: w, height: 184, borderRadius: 14, backgroundColor: bg, alignItems: 'center', justifyContent: 'center', gap: 4, ...ring }}>
      <Tile kind={v.icon} color={v.color} size={56} />
      <Text style={{ marginTop: 10, maxWidth: w - 24, fontSize: 16, fontWeight: 600, color: th.text, ...ell }}>{titleOf(v)}</Text>
      <Text style={{ maxWidth: w - 24, fontSize: 12, color: th.textDim, ...ell }}>{v.folder}</Text>
      <View style={{ marginTop: 8 }}><State v={v} /></View>
    </View>
  );
}

const enter = (no) => goTo(no).catch((e) => toast(errorText(e.code), 'warn'));

export function Chooser() {
  const th = useTheme();
  const st = useStore(app);
  const narrow = useNarrow(620);
  const [at, setAt] = useState(0);               // the card with the focus; after them, Add and Lock All
  const typed = useRef({ s: '', t: 0 });
  const list = ordered(st), n = list.length, w = narrow ? 380 : 200, cols = narrow ? 1 : n === 4 ? 2 : Math.min(3, n);
  const open = list.some((v) => v.open);
  useKeyboard((e) => {
    if (app.get().vsheet || hasTextFocus() || e.meta || e.ctrl || e.alt) return;
    const last = n + (open ? 1 : 0), rtl = direction() === 'rtl', k = e.key;
    const go = { ArrowDown: at >= n ? 0 : cols, ArrowUp: at >= n ? -1 : -cols, ArrowRight: rtl ? -1 : 1, ArrowLeft: rtl ? 1 : -1 }[k];
    if (k === 'Tab') setAt(e.shift ? (at === 0 ? last : at - 1) : at < n ? n : at === last ? 0 : at + 1);
    else if (go) setAt(Math.max(0, Math.min(at >= n ? last : at + go >= n && at + go < n + cols && go === cols ? n : last, at + go)));
    else if (k === 'Enter' || k === 'Return' || k === ' ') { if (at < n) enter(list[at].no); else if (at === n) vsheet('add'); else lockAll(); }
    else if (/^[1-9]$/.test(k) && Number(k) <= n) enter(list[Number(k) - 1].no);
    else if ([...k].length === 1) {
      const now = Date.now(), s = (now - typed.current.t > 1200 ? '' : typed.current.s) + k.toLowerCase(), i = list.findIndex((v) => titleOf(v).toLowerCase().startsWith(s));
      typed.current = { s, t: now };
      if (i >= 0) setAt(i);
    }
  });
  const ring = (i) => ({ borderRadius: 9, border: `2px solid ${at === i ? th.accent : 'transparent'}` });
  return (
    <ScrollView style={{ flex: 1, backgroundColor: th.windowBg }}>
      <View style={{ minHeight: '100%', alignItems: 'center', justifyContent: 'center', padding: 20 }}>
        <Text style={{ fontSize: 22, fontWeight: 600, color: th.text }}>{V('choose')}</Text>
        <Text style={{ marginTop: 6, fontSize: 13, color: th.textDim }}>{V('chooseHint')}</Text>
        {st.gone ? (
          <View style={{ marginTop: 16, width: 460, maxWidth: '100%', flexDirection: 'row', alignItems: 'center', gap: 12, padding: 12, borderRadius: 10, backgroundColor: th.control }}>
            <Text style={{ flex: 1, minWidth: 0, fontSize: 12, lineHeight: 17, color: th.text }}>{V('leftList', { name: st.gone })}</Text>
            <Button small label={t('passwords.done')} onClick={toldGone} />
          </View>
        ) : null}
        <View style={{ marginTop: 24, width: narrow ? w : cols * w + (cols - 1) * 16, maxWidth: '100%', flexDirection: 'row', flexWrap: 'wrap', gap: narrow ? 8 : 16, justifyContent: 'center' }}>
          {list.map((v, i) => <Card key={v.no} v={v} w={w} focus={i === at} onClick={() => enter(v.no)} />)}
        </View>
        <View style={{ marginTop: 22, flexDirection: 'row', gap: 6 }}>
          <View style={ring(n)}><Button label={t('passwords.menu.addVault')} onClick={() => vsheet('add')} /></View>
          {open ? <View style={ring(n + 1)}><Button label={t('passwords.menu.lockAll')} onClick={lockAll} /></View> : null}
        </View>
      </View>
    </ScrollView>
  );
}

// ---- unlocking one, by its name (Lock.jsx) ----

export function BackToAll() {
  const th = useTheme();
  const st = useStore(app);
  if (!several(st)) return null;
  return (
    <View style={{ position: 'absolute', insetInlineStart: 12, top: 10 }}>
      <ToolbarButton icon={direction() === 'rtl' ? '›' : '‹'} iconSize={20} label={V('all')} color={th.accent} onClick={choose} />
    </View>
  );
}

// the vault's tile with a small padlock on its corner
export function Badge({ v, size = 64, plain }) {
  const th = useTheme();
  if (plain) return <Tile kind={v.icon} color={v.color} size={size} />;
  return (
    <View style={{ width: size + 12, height: size + 8, alignItems: 'center', direction: 'ltr' }}>
      <Tile kind={v.icon} color={v.color} size={size} />
      <View style={{ position: 'absolute', left: size - 12, top: size - 18, width: 26, height: 26, borderRadius: 13, backgroundColor: th.windowBg, alignItems: 'center', justifyContent: 'center' }}>
        <View style={{ width: 22, height: 22, borderRadius: 11, backgroundColor: th.mode === 'dark' ? '#636366' : '#6e6e73', alignItems: 'center', justifyContent: 'center' }}><Glyph kind="lock" size={12} color="#fff" /></View>
      </View>
    </View>
  );
}

// ---- over the list: which vault, and going to another ----

function MenuRow({ tile, label, right, check, onClick }) {
  const th = useTheme();
  const [on, setOn] = useState(false);
  return (
    <View onClick={onClick} onMouseEnter={() => setOn(true)} onMouseLeave={() => setOn(false)} style={{ height: 36, borderRadius: 7, flexDirection: 'row', alignItems: 'center', gap: 9, paddingHorizontal: 8, backgroundColor: on ? th.accent : 'transparent' }}>
      <Text style={{ width: 11, fontSize: 11, fontWeight: 700, color: on ? '#fff' : th.text }}>{check ? '✓' : ''}</Text>
      {tile || null}
      <Text style={{ flex: 1, minWidth: 0, fontSize: 13, fontWeight: tile ? 500 : 400, color: on ? '#fff' : th.text, ...ell }}>{label}</Text>
      {right ? right(on) : null}
    </View>
  );
}

export function Switcher() {
  const th = useTheme();
  const st = useStore(app);
  const [open, setOpen] = useState(false);
  const btn = useRef(null);
  if (!several(st)) return null;
  const v = vaultOf(st.cur, st);
  if (!v) return null;
  const then = (fn) => () => { setOpen(false); fn(); };
  const Sep = () => <View style={{ height: 1, marginVertical: 5, marginHorizontal: 8, backgroundColor: th.separator }} />;
  return (
    <View style={{ paddingHorizontal: 10, paddingTop: 10 }}>
      <View ref={btn} onClick={() => setOpen(!open)} style={{ height: 40, borderRadius: 8, flexDirection: 'row', alignItems: 'center', gap: 9, paddingHorizontal: 8, backgroundColor: th.control, border: `1px solid ${th.separator}` }}>
        <Tile kind={v.icon} color={v.color} size={24} />
        <Text style={{ flex: 1, minWidth: 0, fontSize: 13, fontWeight: 600, color: th.text, ...ell }}>{titleOf(v)}</Text>
        <Text style={{ fontSize: 9, color: th.textDim }}>▼</Text>
      </View>
      {open ? (
        <Overlay panel anchor={btn} onClose={() => setOpen(false)}>
          <View style={{ position: 'absolute', insetInlineStart: 0, top: 44, width: 292, borderRadius: 11, padding: 6, backgroundColor: th.mode === 'dark' ? '#2c2c31' : '#ffffff', border: `1px solid ${th.separator}`, boxShadow: '0 14px 40px rgba(0,0,0,0.35)' }}>
            {ordered(st).map((x) => <MenuRow key={x.no} tile={<Tile kind={x.icon} color={x.color} size={22} />} label={titleOf(x)} check={x.no === st.cur}
              right={(on) => <State v={x} size={11} color={on ? '#fff' : undefined} />} onClick={then(() => enter(x.no))} />)}
            <Sep />
            <MenuRow label={t('passwords.menu.addVault')} onClick={then(() => vsheet('add'))} />
            <MenuRow label={V('settings')} onClick={then(() => vsheet('vaults'))} />
            <MenuRow label={t('passwords.menu.lockAll')} onClick={then(lockAll)} />
          </View>
        </Overlay>
      ) : null}
    </View>
  );
}

// ---- how one looks ----

export function Looks({ value, onChange, autoFocus }) {
  const th = useTheme();
  const st = useStore(app);
  const { title, color, icon } = value, set = (p) => onChange({ ...value, ...p });
  const same = title.trim() && st.vaults.some((v) => v.no !== value.no && titleOf(v).trim().toLowerCase() === title.trim().toLowerCase());
  return (
    <View style={{ gap: 6 }}>
      <View style={{ flexDirection: 'row', gap: 16, alignItems: 'center' }}>
        <Tile kind={icon} color={color} size={72} />
        <View style={{ flex: 1, minWidth: 0, gap: 9 }}>
          <TextInput value={title} onChange={(x) => set({ title: x.slice(0, 40) })} placeholder={V('name')} autoFocus={autoFocus} />
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 7 }}>
            {VAULT_COLORS.map((c) => (
              <View key={c} onClick={() => set({ color: c })} style={{ width: 22, height: 22, borderRadius: 11, border: `2px solid ${c === color ? th.text : 'transparent'}`, alignItems: 'center', justifyContent: 'center' }}>
                <View style={{ width: 14, height: 14, borderRadius: 7, backgroundColor: c }} />
              </View>
            ))}
          </View>
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 4 }}>
            {ICON_SET.map((k) => (
              <View key={k} onClick={() => set({ icon: k })} style={{ width: 23, height: 23, borderRadius: 6, alignItems: 'center', justifyContent: 'center', backgroundColor: k === icon ? th.accent : th.control }}>
                <Glyph kind={k} size={14} color={k === icon ? '#fff' : th.text} />
              </View>
            ))}
          </View>
        </View>
      </View>
      {same ? <Hint>{V('sameName')}</Hint> : null}
    </View>
  );
}

export function RowLine({ icon, label, hint, wrap, children }) {
  const th = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 48, paddingVertical: 5 }}>
      {icon ? <Glyph kind={icon} size={16} color={th.accent} /> : null}
      <View style={{ flex: 1, minWidth: 0 }}>
        <Text style={{ fontSize: 13, color: th.text, ...(wrap ? { lineHeight: 18 } : ell) }}>{label}</Text>
        {hint ? <Text style={{ fontSize: 11, color: th.textDim, lineHeight: 15 }}>{hint}</Text> : null}
      </View>
      {children}
    </View>
  );
}

// ---- adding one ----

// a place for a new file with that name, in the folder of the vaults; "Work 2.kdbx" when there is a "Work.kdbx"
function suggest(name) {
  const base = name.trim().replace(/[/\\\x00-\x1f\x7f]/g, ' ').replace(/^[.\s]+/, '').trim() || t('passwords.file.name');
  for (let i = 1; ; i++) {
    try { return { ...askPlace('suggested', t('passwords.file.name'), `${base}${i > 1 ? ` ${i}` : ''}.kdbx`), suggested: true }; } catch (e) { if (e.code !== 'place-exists' || i > 20) throw e; }
  }
}
const nextLook = () => {
  const used = app.get().vaults, c = VAULT_COLORS.find((x) => !used.some((v) => (v.color || VAULT_COLORS[0]) === x)) || VAULT_COLORS[used.length % VAULT_COLORS.length];
  return { title: '', color: c, icon: ICON_SET.find((k) => k !== 'person' && !used.some((v) => v.icon === k)) || 'folder' };
};
const stem = (f) => String(f || '').replace(/\.kdbx$/i, '');

const taken = (name, st) => st.vaults.some((v) => titleOf(v).trim().toLowerCase() === name.trim().toLowerCase());
// a name none of them has: "Work", "Work 2"
const freeName = (name) => {
  const base = stem(name).trim().slice(0, 36) || t('passwords.file.name'), has = (n) => taken(n, app.get());
  for (let i = 1; ; i++) { const n = i > 1 ? `${base} ${i}` : base; if (!has(n) || i > 20) return n; }
};

// offer: a file that was opened from outside (api.js offered). The same sheet, with that file and nothing else to choose
export function AddVault({ onClose, offer }) {
  const st = useStore(app);
  const [first] = useState(() => st.vaults.length === 1 && !st.vaults[0].typed);       // the one of always has no name yet
  const [step, setStep] = useState(first && !offer ? 'first' : 'add');      // with a file opened from outside, that is the question: the first one takes the name proposed
  const [own, setOwn] = useState(() => { const v = st.vaults[0] || {}; return { no: 0, title: V('first'), color: v.color || VAULT_COLORS[0], icon: v.icon && v.icon !== 'lock' ? v.icon : 'person' }; });
  const [look, setLook] = useState(() => (offer ? { ...nextLook(), title: freeName(offer.name) } : nextLook()));
  const [copy, setCopy] = useState(null);         // the file is a copy of one in the list: { no, file }
  const [touched, setTouched] = useState(false);
  const [how, setHow] = useState(offer ? 'open' : 'new');
  const [method, setMethod] = useState('password');
  const pw = usePassword(PLAIN), pw2 = usePassword(PLAIN), recf = usePassword(PLAIN);
  const [score, setScore] = useState(null);
  const [place, setPlace] = useState(null);      // where the new one goes, when it was chosen
  const [file, setFile] = useState(offer?.token ? offer : null);        // the .kdbx there is
  const [loose, setLoose] = useState(false);     // it was loose in the home: it can be moved to its folder
  const [far, setFar] = useState(null);          // the account it is in step with: { account, object, name }
  const [bringing, setBringing] = useState('');  // from an account: 'pick', then 'wait' until it is here
  const [keyfile, setKeyfile] = useState('');
  const [picking, setPicking] = useState(false);
  const [err, setErr] = useState('');
  const [last, setLast] = useState('');
  const [busy, setBusy] = useState(false);
  const [rec, setRec] = useState(null);
  const fresh = useRef(null);                    // its number while it is being added
  const makes = how !== 'open';
  const withKey = method === 'fido' || method === 'both', k = useVaultKey({ on: withKey, no: st.cur, use: makes ? 'make' : 'open', hold: busy, error: last });
  const needPw = method === 'password' || method === 'passkey' || method === 'both', needKey = method === 'keyfile' || method === 'passkey';
  const leave = () => { if (fresh.current) { try { vaultCall('left', fresh.current); } catch (e) { /* */ } fresh.current = null; } };
  useEffect(() => leave, []);
  useEffect(() => {
    if (!pw.filled || !makes) { setScore(null); return undefined; }
    if (pw.native) { setScore(pw.strength()); return undefined; }
    let live = true;
    reqOf(0, 'strength', { password: pw.text }).then((r) => live && setScore(r)).catch(() => {});
    return () => { live = false; };
  }, [pw.chars, pw.text, pw.native, makes]);
  let where = place, whereErr = '';
  if (makes && !where && step === 'add') { try { where = suggest(look.title); } catch (e) { whereErr = errorText(e.code); } }
  const take = (p) => {
    const same = vaultCall('same', p.token).no;
    if (same >= 0) { toast(V('listed', { name: titleOf(vaultOf(same)) })); onClose(); enter(same); return; }
    setLoose(false);
    setBringing('');
    setFile(p);
    if (!touched) setLook((l) => ({ ...l, title: stem(p.name).slice(0, 40) }));
  };
  const fetch = () => {
    setErr('');
    if (!far || !cloudReady(far)) return;
    app.set((s) => ({ ...s, came: null }));
    try { vaultCall('cloud-fetch', far.account, far.object.trim(), t('passwords.file.name')); setBringing('wait'); } catch (e) { setErr(errorText(e.code)); }
  };
  useEffect(() => {
    if (!st.came || bringing !== 'wait') return;
    const p = st.came.place;
    app.set((s) => ({ ...s, came: null }));
    if (p?.token) { try { take(p); } catch (e) { setBringing('pick'); setErr(errorText(e.code)); } } else { setBringing('pick'); const c = String(p?.error || 'error'); setErr(errorText(errorKeyOf(`vaults-${c}`) ? `vaults-${c}` : `place-${c}`)); }
  }, [st.came]);
  const pickFile = () => { setFar(null); setErr(''); setLoose(false); try { const p = askPlace('open'); if (p) take(p); } catch (e) { setLoose(e.code === 'place-home'); setErr(e.code === 'place-home' ? '' : errorText(e.code)); } };
  const bring = () => { setErr(''); setLoose(false); try { take(vaultCall('bring', t('passwords.file.name'))); } catch (e) { setErr(errorText(String(e.code).replace(/^vaults-/, 'place-'))); } };
  const pickPlace = () => { setErr(''); try { const p = askPlace('save', `${look.title.trim() || t('passwords.file.name')}.kdbx`); if (p) setPlace(p); } catch (e) { setErr(errorText(e.code)); } };
  const clear = () => { pw.clear(); pw2.clear(); k.clear(); };
  const named = () => !makes && touched;         // a file there was: a name typed for it is only for this computer
  // it is in the list: the first one takes its name now, not when its recovery key has been seen, which can be never
  const nameFirst = () => { if (first) { try { vaultCall('set', 0, own.title.trim() || V('first'), own.color, own.icon, true); } catch (e) { /* */ } } };
  const finish = async (no) => {                 // and the window shows the new one
    fresh.current = null;
    try { vaultCall('set', no, look.title.trim(), look.color, look.icon, named()); } catch (e) { /* */ }
    if (far) { try { await cloudOn(no, far); } catch (e) { toast(C('notOn', { why: errorText(e.code) }), 'warn'); } }
    loadVaults();
    app.set((s) => ({ ...s, order: s.order.includes(no) ? s.order : [...s.order, no] }));
    onClose();
    await goTo(no).catch((e) => toast(errorText(e.code), 'warn'));
    if (how === 'import') app.set((s) => ({ ...s, want: 'import' }));
  };
  const go = async () => {
    if (busy) return;
    setErr(''); setLast('');
    if (step === 'first') { setStep('add'); return; }
    if (!look.title.trim()) { setErr(V('needName')); return; }
    if (offer && taken(look.title, st)) { setErr(V('offerName')); return; }
    if (makes && needPw && pw.chars < 8) { setErr(t('passwords.create.short')); return; }
    if (makes && needPw && !samePasswords(pw, pw2)) { setErr(t('passwords.create.mismatch')); return; }
    if (needKey && !keyfile) { setErr(t(makes ? 'passwords.create.needKeyPath' : 'passwords.unlock.needKeyfile')); return; }
    if (makes ? !where : !file) { setErr(whereErr || (makes ? t('passwords.file.needPlace') : V('needFile'))); return; }
    if (makes && far && !cloudReady(far)) { setErr(errorText('vaults-name')); return; }
    if (makes && far && needPw && (score?.score ?? 0) < 3) { setErr(C('strongNew')); return; }
    if (withKey && !k.ready) return;
    setBusy(true);
    app.set((s) => ({ ...s, touch: false, kept: '' }));
    let no = fresh.current;
    try {
      const looks = [look.title.trim(), look.color, look.icon];
      if (no) vaultCall('set', no, ...looks, named());
      else { no = vaultCall('new', ...looks).no; fresh.current = no; vaultCall('open', no); }
      await reqOf(no, 'prepare', makes ? { what: 'create', to: where.token, title: look.title.trim(), color: look.color, icon: look.icon, names: vaultNames() } : { what: 'open', to: file.token, leave: true, names: vaultNames() });
      const args = { method }, native = pw.native, fields = {};
      if (withKey) await k.give(fields, args, no);
      if (method === 'recovery') { if (recf.native) fields.recovery = recf.take(); else args.recovery = recf.text; }
      if (needPw) { if (native) { fields.password = pw.take(); if (makes) fields.repeat = pw2.take(); } else args.password = pw.text; }
      if (needKey && makes) args.newkey = true;
      const files = needKey ? fileReq([keyfile, makes ? 'w' : 'r']) : undefined, op = makes ? 'create' : 'unlock';
      const r = Object.values(fields).some((h) => h > 0) ? await reqSecretOf(no, `vault.${op}`, fields, args, files) : await reqOf(no, op, args, files);
      clear();
      nameFirst();
      if (r.recovery) setRec({ no, code: r.recovery }); else await finish(no);
    } catch (e) {
      const of = e.code === 'copy' && no ? vaultOf(vaultCall('copy-of', no).no) : null;
      setErr(of ? V('isCopy', { name: titleOf(of) }) : e.code === 'mismatch' ? t('passwords.create.mismatch') : e.code === 'vaults-full' ? V('full') : errorText(e.code));
      setLast(e.code);
      clear();
      if (needKey && typeof keyfile !== 'string') setKeyfile('');
      if (of && !makes) { leave(); setCopy({ no: of.no, file }); }      // it isn't added: the place kept for it goes
      else if (no) reqOf(no, 'prepare', { what: '' }).catch(() => {});
    }
    app.set((s) => ({ ...s, touch: false }));
    setBusy(false);
  };
  if (copy) return <CopySheet {...copy} onClose={onClose} />;
  if (rec) {
    const seen = () => { reqOf(rec.no, 'recovery-seen').catch(() => {}); finish(rec.no); };
    return <Sheet title={t('passwords.recovery.title')} width={600}><RecoveryView code={rec.code} both={method === 'both'} onDone={seen} /></Sheet>;
  }
  if (step === 'first') {
    return (
      <Sheet title={V('nameFirst')} onClose={onClose} width={520} footer={[<Button key="c" label={t('passwords.cancel')} onClick={onClose} />, <Button key="g" primary label={t('passwords.file.continue')} onClick={go} />]}>
        <Hint>{V('nameFirstHint')}</Hint>
        <Looks value={own} onChange={setOwn} autoFocus />
        <Hint>{V('nameFirstSame')}</Hint>
      </Sheet>
    );
  }
  if (step === 'where' || bringing) {
    const wait = bringing === 'wait', get = !!bringing;
    const back = () => { setErr(''); setBringing(''); setStep('add'); if (get) setFar(null); };
    return (
      <Sheet title={get ? C('fromTitle') : C('where', { name: look.title.trim() || V('add') })} onClose={onClose} width={520} footer={[<Button key="c" label={t('passwords.cancel')} onClick={back} />,
        <Button key="g" primary disabled={wait || (get && !far) || !cloudReady(far)} label={wait ? C('bringing') : get ? C('bring') : t('passwords.file.continue')} onClick={get ? fetch : () => { setErr(''); setStep('add'); }} />]}>
        <CloudPick none={get} value={far} onChange={(x) => { setErr(''); setFar(x); }} file={get ? `${t('passwords.file.name')}.kdbx` : `${look.title.trim() || t('passwords.file.name')}.kdbx`} />
        {get ? <Hint>{C('fromHint', { folder: `~/${t('passwords.file.name')}` })}</Hint> : far ? <CloudNotes name={far.name} /> : null}
        {err ? <Text style={{ fontSize: 12, color: RED, lineHeight: 17 }}>{err}</Text> : null}
      </Sheet>
    );
  }
  const methods = makes ? ['password', 'fido', 'both', 'keyfile', 'passkey'] : ['password', 'passkey', 'keyfile', 'fido', 'both', 'recovery'];
  return (
    <Sheet title={V(offer ? 'offerTitle' : 'add')} onClose={onClose} width={560} footer={[<Button key="c" label={t('passwords.cancel')} onClick={onClose} />,
      <Button key="g" primary disabled={!busy && withKey && !k.ready} label={busy ? (st.touch ? t('passwords.fido.touchShort') : t(makes ? 'passwords.create.working' : 'passwords.unlock.working')) : V(offer ? 'offerAdd' : makes ? 'make' : 'addIt')} onClick={busy ? undefined : go} />]}>
      {offer ? null : <Segmented appearance="neutral" fill value={how} onChange={(x) => { setHow(x); setFar(null); setMethod('password'); setKeyfile(''); setErr(''); setLoose(false); clear(); }} options={[['new', V('how.new')], ['open', V('how.open')], ['import', V('how.import')]]} />}
      {!makes ? <Group><RowLine icon="drive" label={file ? file.name : V('needFile')} hint={file?.folder}>{offer ? null : <Button small label={file ? t('passwords.file.chooseFolder') : t('passwords.file.openDots')} onClick={pickFile} />}{offer ? null : <Button small label={C('from')} onClick={() => { setFar(null); setErr(''); setBringing('pick'); }} />}</RowLine></Group> : null}
      {loose ? <View style={{ gap: 8 }}><Warning tone="orange">{V('looseHint')}</Warning><View style={{ flexDirection: 'row' }}><Button label={V('moveIn', { folder: `~/${t('passwords.file.name')}` })} onClick={bring} /></View></View> : null}
      <Looks value={look} onChange={(l) => { setTouched(true); setLook(l); }} autoFocus={makes} />
      <Group>
        <RowLine icon="lock" label={t('passwords.create.how')}><Dropdown value={method} onChange={(m) => { setMethod(m); setKeyfile(''); setErr(''); }} width={230} options={methods.map((m) => [m, t(`passwords.method.${m}`)])} /></RowLine>
        {makes ? <RowLine icon="drive" label={where ? where.name : t('passwords.file.needPlace')} hint={where?.folder}><Button small label={t('passwords.file.chooseFolder')} onClick={pickPlace} /></RowLine> : null}
        {makes ? <RowLine icon="cloud" label={far ? C('plus', { name: far.name }) : C('only')} hint={far ? far.object : C('onlyHint')}><Button small label={t('passwords.file.chooseFolder')} onClick={() => { setErr(''); setStep('where'); }} /></RowLine> : null}
        {needKey ? <RowLine icon="key" label={fileName(keyfile) || t(makes ? 'passwords.create.keyWhere' : 'passwords.unlock.noKeyfile')}><Button small label={t(makes ? 'passwords.create.chooseKeyPath' : 'passwords.unlock.chooseKeyfile')} onClick={() => setPicking(true)} /></RowLine> : null}
      </Group>
      {makes && method === 'both' ? <BothNote /> : null}
      {makes && method !== 'password' ? <Hint>{method === 'fido' ? V('fidoOnly') : t(`passwords.create.about.${method}`)}</Hint> : null}
      {needPw ? (
        <View style={{ gap: 8 }}>
          <PasswordField field={pw} placeholder={V(makes ? 'itsPassword' : 'filePassword')} onSubmit={makes ? undefined : go} />
          {makes ? <PasswordField field={pw2} placeholder={t('passwords.create.repeat')} onSubmit={go} /> : null}
          {makes && score ? <StrengthBar score={score.score} bits={score.bits} /> : null}
        </View>
      ) : null}
      {withKey ? <VaultKey k={k} both={method === 'both'} busy={busy && !!st.touch} onSubmit={go} /> : null}
      {method === 'recovery' ? <PasswordField field={recf} placeholder={t('passwords.method.recovery')} onSubmit={go} /> : null}
      {makes && where?.removable ? <Warning tone="orange">{t('passwords.file.removable')}</Warning> : null}
      {(makes ? where && !where.suggested : file) ? <Hint>{t('passwords.file.flatpakHint')}</Hint> : null}
      <Hint>{V(how === 'open' ? 'openHint' : how === 'import' ? 'importHint' : 'newHint')}</Hint>
      {err ? <Text style={{ fontSize: 12, color: RED, lineHeight: 17 }}>{err}</Text> : null}
      {picking ? <FilePicker save={makes} suggest="passwords.key" title={t(makes ? 'passwords.create.chooseKeyPath' : 'passwords.unlock.chooseKeyfile')} onClose={() => setPicking(false)} onPick={(p) => { setKeyfile(p); setPicking(false); }} /> : null}
    </Sheet>
  );
}

// ---- the list of them ----

export function VaultsSettings({ onClose }) {
  const th = useTheme();
  const st = useStore(app);
  const [edit, setEdit] = useState(null);        // the one unfolded, as it is being changed
  const [err, setErr] = useState('');
  const inFile = (v) => /\.kdbx$/i.test(v.file || '');      // the name goes in the file, which is written only while it is open
  const save = async (e) => {
    if (!e || !e.title.trim()) return true;
    const v = vaultOf(e.no), title = e.title.trim();
    if (!v || (inFile(v) && !v.open) || (v.title === title && v.color === e.color && v.icon === e.icon)) return true;
    try {
      if (inFile(v)) await withVault(e.no, () => reqOf(e.no, 'vault-look', { title, color: e.color, icon: e.icon }));
      vaultCall('set', e.no, title, e.color, e.icon, !inFile(v));
      loadVaults();
      if (e.no === app.get().cur) refreshStatus();
      return true;
    } catch (x) { setErr(errorText(x.code)); return false; }
  };
  const fold = async (v) => { setErr(''); if (await save(edit)) setEdit(edit?.no === v.no ? null : { no: v.no, title: titleOf(v), color: v.color, icon: v.icon }); };
  const done = async () => { if (await save(edit)) onClose(); };
  return (
    <Sheet title={V('settingsTitle')} onClose={done} width={600} footer={[<Button key="a" label={t('passwords.menu.addVault')} onClick={async () => { if (await save(edit)) vsheet('add'); }} />, <View key="s" style={{ flex: 1 }} />, <Button key="g" primary label={t('passwords.close')} onClick={done} />]}>
      <Group>{ordered(st).map((v) => (
        <View key={v.no} style={{ paddingVertical: 8, gap: 10 }}>
          <View onClick={() => fold(v)} style={{ flexDirection: 'row', alignItems: 'center', gap: 11, minHeight: 36 }}>
            <Tile kind={v.icon} color={v.color} size={32} />
            <View style={{ flex: 1, minWidth: 0 }}>
              <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, ...ell }}>{titleOf(v)}</Text>
              <Text style={{ fontSize: 11, color: th.textDim, ...ell }}>{v.file ? `${v.folder}/${v.file}` : t('passwords.file.own')}</Text>
            </View>
            {v.no === 0 ? <View style={{ height: 20, borderRadius: 10, paddingHorizontal: 8, justifyContent: 'center', backgroundColor: th.control }}><Text style={{ fontSize: 11, color: th.textDim }}>{V('principal')}</Text></View> : <State v={v} size={11} />}
            <Text style={{ fontSize: 11, color: th.textDim, transform: edit?.no === v.no ? 'rotate(90deg)' : direction() === 'rtl' ? 'rotate(180deg)' : undefined }}>›</Text>
          </View>
          {edit?.no === v.no ? (
            <View style={{ gap: 12, paddingTop: 4, paddingBottom: 6 }}>
              {inFile(v) && !v.open ? (
                <RowLine icon="lock" wrap label={V('openToChange')}><Button small label={t('passwords.file.openDots')} onClick={() => { onClose(); enter(v.no); }} /></RowLine>
              ) : <Looks value={edit} onChange={setEdit} />}
              <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8 }}>
                <Button small label={V('itsSettings')} onClick={async () => { if (!(await save(edit))) return; onClose(); app.set((s) => ({ ...s, want: 'settings' })); await enter(v.no); }} />
                <View style={{ flex: 1 }} />
                {v.no ? <Button small label={V('removeDots')} onClick={async () => { if (await save(edit)) vsheet('remove', { no: v.no }); }} /> : null}
              </View>
            </View>
          ) : null}
        </View>
      ))}</Group>
      {err ? <Text style={{ fontSize: 12, color: RED }}>{err}</Text> : null}
      <Hint>{V('independent')}</Hint>
      <Hint>{V('withFirst')}</Hint>
      <Hint>{V('namesSeen')}</Hint>
    </Sheet>
  );
}

export function RemoveVault({ no, onClose }) {
  const st = useStore(app);
  const [v] = useState(() => vaultOf(no, st) || {});
  const [versions, setVersions] = useState(false);
  const [err, setErr] = useState('');
  const far = away(v);                                      // what LordOS keeps of it may be all there is: removing that isn't offered
  const go = () => {
    setErr('');
    try { vaultCall('remove', no, versions); } catch (e) { setErr(errorText(e.code)); if (app.get().cur === no) goTo(no, true).catch(() => {}); return; }
    const l = loadVaults();
    onClose();
    if (app.get().cur === no) { goTo(0).catch(() => {}); if (l.length > 1) choose(); }
  };
  return (
    <Sheet title={V('removeTitle', { name: titleOf(v) })} onClose={onClose} width={460} footer={[<Button key="c" label={t('passwords.cancel')} onClick={onClose} />, <Button key="g" primary label={V('remove')} onClick={go} />]}>
      <Hint>{V('removeStays')}</Hint>
      <Group><RowLine icon="drive" label={v.file} hint={v.folder} /></Group>
      <Hint>{V('removeAgain')}</Hint>
      <Hint>{V('removeOpen')}</Hint>
      {far ? <Hint>{V('removeNoFile')}</Hint> : <Check on={versions} onChange={setVersions} label={V('removeVersions')} />}
      {err ? <Text style={{ fontSize: 12, color: RED, lineHeight: 17 }}>{err}</Text> : null}
    </Sheet>
  );
}

// a file opened from outside that isn't added, and why
function OfferNo({ o, why, onClose }) {
  return (
    <Sheet title={o.name || V('offerTitle')} onClose={onClose} width={440} footer={[<Button key="c" primary label={t('passwords.close')} onClick={onClose} />]}>
      <Hint>{errorText(`place-${why}`)}</Hint>
    </Sheet>
  );
}

const LIST_MAX = 16;                           // vlist.h VLIST_MAX

// the sheets above, over whatever the window shows
export function VaultSheets() {
  const st = useStore(app), s = st.vsheet;
  const close = () => vsheet(null);
  const o = s || st.phase === 'loading' || st.phase === 'unavailable' || st.hold ? null : st.offers[0];
  // one that is in the list (or was added meanwhile): that vault, and nothing to ask
  useEffect(() => {
    if (!o) return;
    let no = o.listed;
    if (no < 0 && o.token && st.phase !== 'none') { try { no = vaultCall('same', o.token).no; } catch (e) { /* asked about */ } }
    if (no >= 0) { nextOffer(); if (vaultOf(no) && no !== app.get().cur) enter(no); else app.set((x) => ({ ...x, view: null })); }
  }, [o?.key, st.phase]);
  if (o && o.listed < 0) {
    const why = o.why || (st.vaults.length >= LIST_MAX ? 'full' : '');
    if (why) return <OfferNo key={o.key} o={o} why={why} onClose={nextOffer} />;
    if (st.phase !== 'none') return <AddVault key={o.key} offer={o} onClose={nextOffer} />;      // with no vault yet, the welcome screen asks (Lock.jsx)
  }
  if (!s) return null;
  if (s.kind === 'add') return <AddVault onClose={close} />;
  if (s.kind === 'vaults') return <VaultsSettings onClose={close} />;
  if (s.kind === 'remove') return <RemoveVault no={s.no} onClose={close} />;
  if (s.kind === 'move') return <MoveSheet ids={s.ids} title={s.title} onClose={close} />;
  return null;
}
