// safesheets.jsx — the sheets for safes (docs/ENCRYPTED-DISKS.md sections 4 and 5): a new one, its recovery key, opening
// it, the program that keeps it open, the ways to open it and when it closes by itself. Files draws them over its window
// (<SafeSheets>); what the Passwords app asks for is drawn by the desktop itself (<SafePrompt />, mounted by startShell):
// Passwords is an isolated app, and no password, recovery key or security key of a safe passes through it. None of it
// shows without lord.safe (safe.js safesAvailable). The rules are safemodel.js's.
//
// Every sheet is the person's alone at every Hands level (handsDeny 'never', docs/HANDS.md), as Passwords' window is.
//
// Passwords: only secret fields (PasswordField's native kind). This side has a handle and a count. Unlike the older forms,
// these never fall back to an ordinary field: where a secret field can't be typed into (a remote viewer, the
// on-screen keyboard, no keyboard of this computer) they say so and take nothing (Secret below).
import { createContext, useContext, useEffect, useRef, useState } from 'react';
import { View, Text, addListener, mainBox } from '@lordos/runtime';
import { Button, TextInput, ScrollView, Toggle, Segmented, Spinner, FormFields } from './components.jsx';
import { Checkbox, Dropdown, Hairline, ProgressBar, spacing, typeScale } from './controls.jsx';
import { PasswordField, usePassword, samePasswords, refreshPasswordKind } from './passwordfield.jsx';
import { DenyView } from './handsscope.js';
import { WindowSheet, OverlayLayer } from './layers.js';
import { FilePicker } from './filepicker.jsx';
import { useTheme, ThemeContext, DEFAULT_TOKENS, shellTokens } from './theme.js';
import { useStore } from './store.js';
import { print } from './print.js';
import { getApp, wm } from './windows.js';
import { formatBytes } from './system.js';
import { direction, formatNumber, t as tr } from './i18n.js';
import { notify } from './notify.js';
import * as fs from './fs.js';
import { fileshare } from './fileshare.js';
import { safes, safesAvailable, useSafes, safeAsked, oweRecovery, recoveryNoted, tellRescued } from './safe.js';
import { safesGrow } from './safenative.js';
import * as M from './safemodel.js';
import { LockGlyph, SafeIcon } from './fileglyphs.jsx';

const RED = '#ff453a';
const LABEL_W = 112;
const errText = (code) => { const k = M.errorKey(code); return k ? tr(k, { count: M.PASSWORD_MIN }) : ''; };
// a sentence that begins with a safe's or a program's name still reads in the language's direction
const lead = (s) => (direction() === 'rtl' ? `\u200f${s}` : s);
const shortPath = (p) => { const h = fs.home(); return p === h ? '~' : p.startsWith(`${h}/`) ? `~${p.slice(h.length)}` : p; };

// ---- pieces ----

// the desktop's own prompt (SafePrompt) instead of a window's sheet
const OnDesktop = createContext(false);

// title, a body that scrolls when the window is small, and a footer. onClose: Escape and ✕-less Cancel. over: what covers
// the sheet (the file dialog); then Escape is its own.
function Sheet({ title, sub, icon, onClose, children, footer, width = 500, over }) {
  const t = useTheme();
  const desktop = useContext(OnDesktop);
  const live = useRef(null);
  live.current = over ? null : onClose;
  useEffect(() => addListener('keydown', (e) => { if (e.key === 'Escape') live.current?.(); }), []);
  const sheet = (
      <DenyView handsDeny="never" handsSurface="safes" modal onMouseDown={(e) => e.stopPropagation()} style={{ position: 'absolute', ...(desktop ? mainBox() : { left: 0, top: 0, right: 0, bottom: 0 }), direction: direction(), backgroundColor: 'rgba(0,0,0,0.3)', alignItems: 'center', justifyContent: 'center' }}>
        <View accessibilityRole="dialog" accessibilityLabel={title} style={{ width, maxWidth: '94%', maxHeight: '94%', borderRadius: t.groupRadius + 2, backgroundColor: t.windowBg, border: `1px solid ${t.separator}`, boxShadow: '0 14px 36px rgba(0,0,0,0.45)', overflow: 'hidden' }}>
          <ScrollView style={{ flex: -1 }}>
            <View style={{ padding: spacing.xl, paddingBottom: spacing.m, gap: spacing.m }}>
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.m }}>
                {icon || null}
                <View style={{ flex: 1, minWidth: 0, gap: 3 }}>
                  <Text style={{ fontSize: typeScale.headline, fontWeight: 600, color: t.text, textAlign: 'start' }}>{lead(title)}</Text>
                  {sub ? <Text style={{ fontSize: typeScale.callout, lineHeight: 1.4, color: t.textDim, textAlign: 'start' }}>{sub}</Text> : null}
                </View>
              </View>
              {children}
            </View>
          </ScrollView>
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', justifyContent: 'flex-end', gap: spacing.s, paddingHorizontal: spacing.xl, paddingVertical: spacing.m }}>
            <Hairline edge="top" />
            {footer}
          </View>
        </View>
        {/* the file dialog fills what it is in: the window, or on the desktop a box of its own */}
        {over && desktop ? (
          <View style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: 'rgba(0,0,0,0.3)', alignItems: 'center', justifyContent: 'center' }}>
            <View style={{ width: 860, maxWidth: '92%', height: 560, maxHeight: '88%', borderRadius: t.groupRadius + 2, border: `1px solid ${t.separator}`, boxShadow: '0 14px 36px rgba(0,0,0,0.45)', overflow: 'hidden' }}>{over}</View>
          </View>
        ) : over || null}
      </DenyView>
  );
  return desktop ? sheet : <WindowSheet>{sheet}</WindowSheet>;
}
// its lock as it is now
const StateIcon = ({ path }) => <SafeIcon size={44} open={M.isOpenState(useSafes()[path])} />;
const Dim = ({ children, style }) => { const t = useTheme(); return <Text style={{ fontSize: typeScale.callout, lineHeight: 1.4, color: t.textDim, textAlign: 'start', ...style }}>{children}</Text>; };
const Head = ({ children }) => { const t = useTheme(); return <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{children}</Text>; };
const Problem = ({ children }) => (children ? <Text accessibilityRole="alert" style={{ fontSize: typeScale.callout, lineHeight: 1.4, color: RED, textAlign: 'start' }}>{children}</Text> : null);

// a label at the start and its control; a long label takes a second line
function Row({ label, children }) {
  const t = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.m }}>
      <Text style={{ width: LABEL_W, fontSize: typeScale.body, color: t.textDim, textAlign: 'end' }}>{label}</Text>
      <View style={{ flex: 1, minWidth: 0 }}>{children}</View>
    </View>
  );
}

// a calm box: what the security key is waiting for, or what must be known before going on
function Note({ children, spin, glyph, tone }) {
  const t = useTheme();
  const c = tone === 'warn' ? '#ff9f0a' : t.accent;
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.m, paddingHorizontal: spacing.m, paddingVertical: 10, borderRadius: 8, backgroundColor: t.control }}>
      {spin ? <Spinner size={16} color={c} /> : glyph ? <View style={{ width: 16, alignItems: 'center' }}>{glyph}</View> : <Text style={{ width: 16, fontSize: 13, fontWeight: 700, color: c, textAlign: 'center' }}>!</Text>}
      <Text style={{ flex: 1, fontSize: typeScale.callout, lineHeight: 1.4, color: t.text, textAlign: 'start' }}>{children}</Text>
    </View>
  );
}

// A security key seen from the front, for the notes about it: drawn, one color
function KeyGlyph({ color, size = 16 }) {
  const s = size;
  return (
    <View style={{ width: s, height: s, alignItems: 'center', direction: 'ltr' }}>
      <View style={{ width: s * 0.3, height: s * 0.24, border: `1.5px solid ${color}`, borderBottomWidth: 0 }} />
      <View style={{ width: s * 0.56, height: s * 0.74, borderRadius: s * 0.14, backgroundColor: color, alignItems: 'center', justifyContent: 'center' }}>
        <View style={{ width: s * 0.26, height: s * 0.26, borderRadius: s * 0.13, backgroundColor: 'rgba(255,255,255,0.9)' }} />
      </View>
    </View>
  );
}

// ---- secrets ----

// One password: a secret field, or a line that says why it can't be typed now. Never an ordinary field.
function Secret({ field, quiet, ...props }) {
  useEffect(() => {
    refreshPasswordKind();
    if (field.native) return undefined;
    const id = setInterval(refreshPasswordKind, 1500);      // the viewer left, the on-screen keyboard closed: the field comes
    return () => clearInterval(id);
  }, [field.native]);
  if (field.native) return <PasswordField field={field} {...props} />;
  return quiet ? null : <Note tone="warn">{tr('safes.noKeyboard')}</Note>;
}

const STRENGTH = ['#ff453a', '#ff9f0a', '#ffd60a', '#30d158', '#30d158'];
function Strength({ field }) {
  const t = useTheme();
  const s = field.filled ? field.strength() : null;
  if (!s) return <Text style={{ height: 14, fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{errText('short')}</Text>;
  const score = Math.max(0, Math.min(4, Math.floor(s.score) || 0));
  return (
    <View style={{ height: 14, flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>
      <View style={{ width: 120, flexDirection: 'row', gap: 3, direction: direction() }}>
        {[0, 1, 2, 3].map((i) => <View key={i} style={{ flex: 1, height: 4, borderRadius: 2, backgroundColor: i < Math.max(1, score) ? STRENGTH[score] : t.control }} />)}
      </View>
      <Text style={{ fontSize: typeScale.caption, color: t.textDim }}>{tr(`passwords.strength.${score}`)}</Text>
    </View>
  );
}

// a new password and its repeat, side by side
function NewPassword({ pw, again, onSubmit, onCancel, autoFocus }) {
  return (
    <View style={{ gap: spacing.s }}>
      <View style={{ flexDirection: 'row', gap: spacing.s }}>
        <View style={{ flex: 1, minWidth: 0 }}><Secret field={pw} placeholder={tr('passwords.method.password')} autoFocus={autoFocus} onSubmit={onSubmit} onCancel={onCancel} /></View>
        {again.native ? <View style={{ flex: 1, minWidth: 0 }}><Secret field={again} quiet placeholder={tr('safes.repeat')} onSubmit={onSubmit} onCancel={onCancel} /></View> : null}
      </View>
      {pw.native ? <Strength field={pw} /> : null}
    </View>
  );
}

const WAY_LABEL = { password: 'passwords.method.password', key: 'passwords.method.fido', recovery: 'passwords.method.recovery' };
// Showing one of a safe's ways: which, and its field. fields(proof): the handles for the native, which spends them.
function useUnlock(ways) {
  const pw = usePassword(), rec = usePassword(), pin = usePassword();
  const [picked, setPicked] = useState(null);
  const way = picked && M.hasWay(ways, picked) ? picked : M.firstWay(ways);
  const clear = () => { pw.clear(); rec.clear(); pin.clear(); };
  return {
    pw, rec, pin, way, clear,
    pick: (w) => { clear(); setPicked(w); },
    ready: way === 'key' || (way === 'password' ? pw.native && pw.filled : rec.native && rec.filled),
    fields: (proof) => {
      const f = way === 'password' ? pw : way === 'recovery' ? rec : pin;
      const name = { password: 'password', recovery: 'recovery', key: 'pin' }[way];
      const handle = f.native && f.filled ? f.take() : 0;
      return handle > 0 ? { [proof ? `proof${name[0].toUpperCase()}${name.slice(1)}` : name]: handle } : {};
    },
  };
}
// quiet: the sheet has said already that nothing can be typed
function Unlock({ ways, u, onSubmit, onCancel, autoFocus, quiet }) {
  const t = useTheme();
  const kinds = M.WAY_KINDS.filter((k) => M.hasWay(ways, k));
  return (
    <View style={{ gap: spacing.m }}>
      {kinds.length > 1 ? <Segmented appearance="neutral" fill value={u.way} onChange={u.pick} options={kinds.map((k) => [k, tr(WAY_LABEL[k])])} /> : null}
      {u.way === 'password' ? <Secret key="p" quiet={quiet} field={u.pw} autoFocus={autoFocus} placeholder={tr('passwords.method.password')} onSubmit={onSubmit} onCancel={onCancel} /> : null}
      {u.way === 'recovery' ? <Secret key="r" quiet={quiet} field={u.rec} autoFocus={autoFocus} placeholder="XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX" onSubmit={onSubmit} onCancel={onCancel} /> : null}
      {u.way === 'key' ? (
        <>
          <Note glyph={<KeyGlyph color={t.accent} />}>{tr('safes.key.how')}</Note>
          <Secret key="k" field={u.pin} quiet placeholder={tr('passwords.fido.pinOptional')} onSubmit={onSubmit} onCancel={onCancel} />
        </>
      ) : null}
    </View>
  );
}

// what is going on while the native works: the security key's turn is said large
const Step = ({ step, idle }) => (step === 'touch' || step === 'insert' ? <Note spin>{tr(step === 'touch' ? 'passwords.fido.touch' : 'safes.key.insert')}</Note> : idle ? <Note spin>{idle}</Note> : null);

// one native request at a time: { busy, step, error, run(fn, ok, more) }. fn(step) returns the promise; closing the sheet cancels it. more:
// late(r), what was made all the same once the sheet had gone; bad(code, here), it failed, with the sheet still here or not
function useWork() {
  const [st, setSt] = useState({ busy: false, step: '', error: '' });
  const now = useRef(null), alive = useRef(true);
  useEffect(() => () => { alive.current = false; now.current?.cancel?.(); }, []);
  const put = (x) => { if (alive.current) setSt((s) => ({ ...s, ...x })); };
  return {
    ...st,
    clear: () => put({ error: '' }),
    fail: (error) => put({ error }),
    cancel: () => now.current?.cancel?.(),
    discard: () => now.current?.discard?.(),
    alive: () => alive.current,
    run: (fn, ok, { late, bad } = {}) => {
      if (now.current) return;
      put({ busy: true, step: '', error: '' });
      const p = fn((step) => put({ step }));
      now.current = p;
      p.then((r) => { now.current = null; put({ busy: false, step: '' }); if (!alive.current) late?.(r); else if (ok) ok(r); },
        (e) => { now.current = null; put({ busy: false, step: '', error: e?.code || 'failed' }); bad?.(e?.code || 'failed', alive.current); });
    },
  };
}

// a safe's header: its ways, its size, its choices. round: another number reads it again
function useInfo(path, round = 0) {
  const [st, setSt] = useState({ info: null, error: '' });
  useEffect(() => {
    let live = true;
    const p = safes.info(path);
    p.then((info) => live && setSt({ info, error: '' }), (e) => live && setSt({ info: null, error: e?.code || 'failed' }));
    return () => { live = false; p.cancel?.(); };
  }, [path, round]);
  return [st.info, st.error, (info) => setSt((s) => ({ ...s, info: { ...s.info, ...info } }))];
}
const Waiting = () => <View style={{ height: 60, alignItems: 'center', justifyContent: 'center' }}><Spinner size={20} /></View>;

// ---- New safe ----

const namesIn = (dir) => { try { return lord.fs.list(dir).map((e) => e.name); } catch (e) { return []; } };
// the sizes offered are whole: "5 GB", where formatBytes says "5.0 GB"
const sizeName = (s) => { const g = Math.round(s / 1024 ** 3); return g >= 1024 ? `${formatNumber(g / 1024)} TB` : `${formatNumber(g)} GB`; };
const freeIn = (dir) => { try { return fs.free(dir).free; } catch (e) { return 0; } };

function NewSafe({ dir: from, mounts, onClose, onMade }) {
  const t = useTheme();
  const [dir, setDir] = useState(from);
  const [name, setName] = useState(() => M.freeSafeName(tr('safes.new.defaultName'), namesIn(from)));
  const [size, setSize] = useState(null);                 // null: the usual one for where it goes
  const [password, setPassword] = useState(true);
  const [key, setKey] = useState(false);
  const [keep, setKeep] = useState(false);
  const [picking, setPicking] = useState(false);
  const pw = usePassword(), again = usePassword(), pin = usePassword();
  const w = useWork();
  const place = M.placeFor({ dir, home: fs.home(), volumes: fs.volumes(), mounts, remote: fs.isRemote(dir) });
  const free = place.ok ? freeIn(dir) : 0;
  const choices = M.sizeChoices(free, place);
  const chosen = size && choices.includes(size) ? size : M.usualSize(free, place);
  const whole = place.full && !safesGrow();               // no holes on that disk, and its file isn't made to grow
  const close = () => { if (w.busy) w.cancel(); onClose(); };
  useEffect(() => { if (w.error) w.clear(); }, [name, dir, password, key, pw.chars, again.chars]);
  const go = () => {
    if (w.busy) return;
    const bad = M.formProblem({ name, place, size: chosen, password, key, chars: pw.chars, same: password && pw.native && samePasswords(pw, again) });
    if (bad) { w.fail(bad); return; }
    const path = M.safeFile(dir, name);
    let taken = false;
    try { fs.stat(path); taken = true; } catch (e) { taken = false; }
    if (taken) { w.fail('exists'); return; }
    const fields = {};
    if (password) { fields.password = pw.take(); fields.repeat = again.take(); }
    if (key && pin.native && pin.filled) fields.pin = pin.take();
    w.run((step) => safes.create(path, { size: chosen, password, key, keep: password && keep }, fields, step), (r) => onMade({ path, mount: r.mount, code: r.recovery }), { late: (r) => oweRecovery(path, { code: r.recovery, mount: r.mount }) });
  };
  const nameBad = name.trim() ? M.nameProblem(name) : null;
  const said = nameBad ? tr(`safes.name.${nameBad}`) : !place.ok ? tr(`safes.place.${place.why}`) : !choices.length ? errText('space')
    : w.error === 'no-way' || w.error === 'name-empty' ? tr(`safes.new.${w.error}`) : errText(w.error);
  return (
    <Sheet title={tr('safes.new.title')} sub={tr('safes.new.what')} icon={<SafeIcon size={44} />} onClose={close}
      over={picking ? <FilePicker mode="folder" title={tr('safes.new.pick')} start={dir} cloud={false} finalPick onClose={() => setPicking(false)} onPick={(p) => { setPicking(false); setDir(Array.isArray(p) ? p[0] : p); }} /> : null}
      footer={<><Button label={tr('files.cancel')} onClick={close} />
        <Button primary busy={w.busy} label={tr(w.busy ? 'safes.new.making' : 'cloud.crypt.create')} onClick={go} disabled={!!nameBad || !place.ok || !choices.length} /></>}>
      <FormFields>
        <View style={{ gap: spacing.m, opacity: w.busy ? 0.5 : 1, pointerEvents: w.busy ? 'none' : undefined }}>
          <Row label={tr('passwords.cats.name')}><TextInput autoFocus selectAll spellCheck={false} value={name} onChange={setName} onSubmit={go} onCancel={close} accessibilityLabel={tr('passwords.cats.name')} /></Row>
          <Row label={tr('safes.new.where')}>
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>
              <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.body, color: t.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{shortPath(dir)}</Text>
              <Button small label={tr('safes.new.change')} onClick={() => setPicking(true)} />
            </View>
          </Row>
          {place.ok && choices.length ? (
            <Row label={tr('safes.new.size')}>
              <View style={{ gap: 4 }}>
                <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.m }}>
                  <Dropdown width={190} value={chosen} onChange={setSize} options={choices.map((s) => [s, s === M.usualSize(free, place) ? tr('safes.new.suggested', { size: sizeName(s) }) : sizeName(s)])} />
                  <Dim style={{ flex: 1 }}>{tr('safes.new.free', { size: formatBytes(free) })}</Dim>
                </View>
                <Dim>{tr(whole ? 'safes.new.whole' : 'safes.new.grows', { size: sizeName(chosen) })}</Dim>
                {!whole && M.isLarge(chosen, free) ? <Dim>{tr('safes.new.large')}</Dim> : null}
              </View>
            </Row>
          ) : null}
          <View style={{ height: 1, backgroundColor: t.separator }} />
          <Head>{tr('safes.new.ways')}</Head>
          <Checkbox checked={password} onChange={(v) => { setPassword(v); pw.clear(); again.clear(); if (!v) setKeep(false); }} label={tr('passwords.method.password')} />
          {password && !w.busy ? <View style={{ paddingInlineStart: 20 }}><NewPassword pw={pw} again={again} onSubmit={go} onCancel={close} /></View> : null}
          <Checkbox checked={key} onChange={(v) => { setKey(v); pin.clear(); }} label={tr('passwords.method.fido')} />
          {/* (while it works the fields are gone: lord-server took what was in them) */}
          {key && !w.busy ? (
            <View style={{ gap: spacing.s, paddingInlineStart: 20 }}>
              <Dim>{tr('safes.key.create')}</Dim>
              <Secret field={pin} quiet placeholder={tr('passwords.fido.pinOptional')} onSubmit={go} onCancel={close} />
            </View>
          ) : null}
          {getApp('passwords') ? <Checkbox checked={password && keep} disabled={!password} onChange={setKeep} label={tr('safes.new.keep')} /> : null}
        </View>
      </FormFields>
      <Step step={w.step} />
      <Problem>{said}</Problem>
    </Sheet>
  );
}

// ---- the recovery key ----

// Shown once. Done waits for one of its groups typed back; there is no other way out, so it can't be closed by mistake.
// left: what a failing disk left undone (safemodel.js leftOf). A sheet that goes before the person has written the key down hands it to the desktop
function RecoveryKey({ path, mount, code, left, onDone }) {
  const t = useTheme();
  const name = M.safeName(path);
  const groups = M.recoveryGroups(code);
  const [asked] = useState(() => M.askedGroup(code));
  const [typed, setTyped] = useState('');
  const [saving, setSaving] = useState(false);
  const [said, setSaid] = useState('');
  const ok = M.groupMatches(code, asked, typed);
  const failed = left ? tr(`safes.recovery.left.${left}`) : '';
  const text = `${tr('safes.recovery.paperTitle', { name })}\n\n${code}\n\n${left === 'unsure' ? failed : tr('safes.recovery.paperBody')}\n`;
  const noted = useRef(false);
  useEffect(() => () => { if (!noted.current) oweRecovery(path, { code, left, mount }); }, []);
  const done = () => { if (ok) { noted.current = true; recoveryNoted(code); onDone(); } };
  const write = fs.useWrite();
  const save = (file) => {
    setSaving(false);
    const at = M.recoveryPlace(file, { path, mount });
    if (at === 'inside') { setSaid(tr('safes.recovery.inside')); return; }
    write(file, text).then(() => setSaid(tr(at === 'beside' ? 'safes.recovery.beside' : 'passwords.recovery.saved')), (e) => setSaid(String(e?.message || e)));
  };
  const lines = [groups.slice(0, 4), groups.slice(4)];
  return (
    <Sheet title={tr('safes.recovery.title', { name })} sub={left === 'unsure' ? undefined : tr('safes.recovery.why')} icon={<SafeIcon size={44} open />}
      over={saving ? <FilePicker mode="save" name={`${name} - ${tr('passwords.method.recovery')}.txt`} title={tr('passwords.recovery.save')} finalPick onClose={() => setSaving(false)} onPick={(p) => save(Array.isArray(p) ? p[0] : p)} /> : null}
      footer={<Button primary label={tr('passwords.recovery.done')} disabled={!ok} onClick={done} />}>
      {failed ? <Note tone="warn">{failed}</Note> : null}
      {/* the digits read left to right in every language; out of every capture, as a password is */}
      <View protected style={{ paddingVertical: 14, borderRadius: 10, gap: 6, border: `1px solid ${t.separator}`, backgroundColor: t.control, alignItems: 'center', direction: 'ltr' }}>
        {lines.map((l, i) => (
          <View key={i} style={{ flexDirection: 'row', gap: 14 }}>
            {l.map((g, j) => (
              <View key={g} style={{ alignItems: 'center', gap: 1 }}>
                <Text style={{ fontSize: 9, fontWeight: 600, color: t.textDim }}>{String(i * 4 + j + 1)}</Text>
                <Text style={{ fontSize: 17, fontWeight: 600, color: t.text, fontFamily: 'monospace' }}>{g}</Text>
              </View>
            ))}
          </View>
        ))}
      </View>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', justifyContent: 'center', gap: spacing.s }}>
        {print.available() ? <Button label={tr('passwords.recovery.print')} onClick={() => print.open({ title: tr('safes.recovery.paperTitle', { name }), text, mono: true, secret: true })} /> : null}
        <Button label={tr('passwords.recovery.save')} onClick={() => setSaving(true)} />
      </View>
      {said ? <Dim style={{ textAlign: 'center' }}>{said}</Dim> : null}
      <Note tone="warn">{tr('safes.recovery.nobody')}</Note>
      <View style={{ gap: 6 }}>
        <Text style={{ fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>{tr('safes.recovery.type', { n: asked + 1 })}</Text>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>
          <View protected style={{ width: 130 }}><TextInput secret spellCheck={false} writing={false} value={typed} onChange={(v) => setTyped(v.slice(0, 12))} placeholder="XXXXX" onSubmit={done} accessibilityLabel={tr('safes.recovery.type', { n: asked + 1 })} style={{ direction: 'ltr' }} /></View>
          {typed.trim().length >= 5 ? <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: ok ? '#30a14e' : RED }}>{ok ? '✓' : tr('safes.recovery.notIt')}</Text> : null}
        </View>
      </View>
    </Sheet>
  );
}

// ---- opening ----

function OpenSafe({ path, onClose, onOpened, onRescue }) {
  const desktop = useContext(OnDesktop);
  const name = M.safeName(path);
  const [info, failed] = useInfo(path);
  const ways = info?.ways || [];
  const u = useUnlock(ways);
  const w = useWork();
  const close = () => { if (w.busy) w.cancel(); u.clear(); safes.settle(path); onClose(); };
  const go = (way = u.way) => {
    if (w.busy || (way !== 'passwords' && !u.ready)) return;
    const fields = way === 'passwords' ? {} : u.fields(false);
    w.run((step) => safes.open(path, { way }, fields, step), (r) => onOpened(path, r.mount));
  };
  const error = failed || w.error;
  return (
    <Sheet title={tr('safes.open.title', { name })} sub={shortPath(fs.parent(path))} icon={<SafeIcon size={44} />} width={440} onClose={close}
      footer={failed ? <Button label={tr('files.close')} onClick={close} /> : (
        <>
          {info?.kept ? <Button label={tr('safes.open.withPasswords')} disabled={w.busy} onClick={() => go('passwords')} /> : null}
          {info?.kept ? <View style={{ flexGrow: 1 }} /> : null}
          <Button label={tr('files.cancel')} onClick={close} />
          <Button primary busy={w.busy} label={tr(w.busy ? 'safes.open.opening' : 'files.menu.open')} disabled={!info || !u.ready} onClick={() => go()} />
        </>
      )}>
      {!info && !failed ? <Waiting /> : null}
      {info && !w.busy ? <Unlock ways={ways} u={u} autoFocus onSubmit={() => go()} onCancel={close} /> : null}
      {w.busy ? <Step step={w.step} idle={tr('safes.open.opening')} /> : null}
      <Problem>{errText(error)}</Problem>
      {w.error === 'check' && onRescue ? <View style={{ alignItems: 'flex-start' }}><Button small label={tr('safes.rescue.ask')} onClick={() => { close(); onRescue(path); }} /></View> : null}
      {error === 'vault-locked' ? <View style={{ alignItems: 'flex-start' }}><Button small label={tr('safes.open.unlockPasswords')} onClick={() => { wm.open('passwords'); if (desktop) close(); }} /></View> : null}
    </Sheet>
  );
}

// ---- something is using it ----

function BusySafe({ path, onClose, onClosed }) {
  const t = useTheme();
  const st = useSafes()[path] || M.CLOSED;
  const name = M.safeName(path);
  const closing = st.state === 'closing';
  const by = st.by || [];
  const last = useRef(by);
  if (by.length) last.current = by;                       // still listed while it tries again
  const users = last.current;
  // it closed by itself, or in another window
  useEffect(() => { if (st.state === 'closed') onClose(); }, [st.state]);
  const leave = () => { safes.leave(path); onClose(); };
  const again = () => { if (!closing) safes.close(path).then(() => onClosed(path), () => {}); };
  const line = (u) => (u.app && u.file ? tr('safes.busy.has', { app: u.app, file: u.file }) : tr('safes.busy.uses', { app: u.app || tr('safes.busy.someApp') }));
  return (
    <Sheet title={tr('safes.busy.title', { name })} sub={tr('safes.busy.why')} icon={<SafeIcon size={44} open />} width={440} onClose={leave}
      footer={<><Button label={tr('safes.busy.leave')} onClick={leave} disabled={closing} /><Button primary busy={closing} label={tr('remotedesk.tryAgain')} onClick={again} /></>}>
      <View style={{ gap: 6, padding: spacing.m, borderRadius: 8, backgroundColor: t.control }}>
        {users.length ? users.slice(0, 8).map((u, i) => <Text key={i} style={{ fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>{lead(line(u))}</Text>)
          : <Text style={{ fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>{line({})}</Text>}
        {users.length > 8 ? <Dim>…</Dim> : null}
      </View>
    </Sheet>
  );
}

// ---- the ways to open it ----

function WaysToOpen({ path, onClose, onRecovery }) {
  const t = useTheme();
  const name = M.safeName(path);
  const [round, setRound] = useState(0);
  const reread = () => setRound((n) => n + 1);
  const [info, failed, patch] = useInfo(path, round);
  const [note, setNote] = useState('');                    // what the disk left undone in the last change
  const [job, setJob] = useState(null);                   // { kind: 'password' | 'key' | 'remove' | 'recovery', way }
  const pw = usePassword(), again = usePassword(), pin = usePassword();
  const all = info?.ways || [];
  const proofs = M.proofWays(all, job?.kind === 'remove' ? job.way.id : null);
  const u = useUnlock(proofs);
  const w = useWork();
  const start = (j) => { w.clear(); setNote(''); setJob(j); };
  const back = () => { if (w.busy) w.cancel(); u.clear(); pw.clear(); again.clear(); pin.clear(); w.clear(); setJob(null); };
  const close = () => { if (w.busy) w.cancel(); onClose(); };
  const named = (x) => (x.kind === 'key' && x.label ? x.label : tr(WAY_LABEL[x.kind]));
  const go = () => {
    if (w.busy || !u.ready) return;
    if (job.kind === 'password') {
      if (pw.chars < M.PASSWORD_MIN) { w.fail('short'); return; }
      if (!samePasswords(pw, again)) { w.fail('mismatch'); return; }
    }
    const fields = u.fields(true);
    if (job.kind === 'password') { fields.password = pw.take(); fields.repeat = again.take(); }
    if (job.kind === 'key' && pin.native && pin.filled) fields.pin = pin.take();
    // left: the disk failed in the middle. What the list says then isn't enough
    const unknown = () => { setNote(tr('safes.err.unsure')); setJob(null); };
    const said = ({ ways, left }) => {
      patch({ ways });
      if (left === 'data') setNote(tr('safes.ways.left', { way: named(job.way) }));
      else if (left) { unknown(); reread(); return; }
      setJob(null);
    };
    // after an error the list is what is in the file, not what was there before
    const bad = (code, here) => {
      if (!here) { if (code === 'unsure') notify({ app: 'files', title: name, body: tr(job.kind === 'recovery' ? 'safes.ways.recoveryLost' : 'safes.err.unsure') }); return; }
      if (code === 'cancelled') return;
      if (code === 'unsure') { if (job.kind === 'recovery') { setNote(tr('safes.ways.recoveryLost')); setJob(null); } else unknown(); w.clear(); }
      reread();
    };
    if (job.kind === 'recovery') {
      w.run((step) => safes.newRecovery(path, { proof: u.way }, fields, step), (r) => onRecovery(path, r), { bad, late: (r) => oweRecovery(path, { code: r.recovery, left: r.left }) });
      return;
    }
    if (job.kind === 'remove') { w.run((step) => safes.removeWay(path, { id: job.way.id, proof: u.way }, fields, step), said, { bad }); return; }
    w.run((step) => safes.addWay(path, { kind: job.kind, label: '', proof: u.way }, fields, step), said, { bad });
  };
  const problem = failed ? errText(failed) : w.error === 'failed' ? tr('safes.ways.nothing') : errText(w.error);
  if (job) {
    const title = job.kind === 'remove' ? tr('safes.ways.removeTitle', { way: named(job.way) }) : tr(`safes.ways.${{ password: 'addPassword', key: 'addKey', recovery: 'newRecovery' }[job.kind]}`).replace(/\s*(…|\.\.\.)$/, '');
    return (
      <Sheet title={title} sub={{ recovery: `${tr('safes.ways.recoveryNote')} ${tr('safes.ways.oldCopies')}`, remove: tr('safes.ways.oldCopies'), key: tr('safes.ways.keyNote') }[job.kind]} icon={<StateIcon path={path} />} width={460} onClose={back}
        footer={<><Button label={tr('files.menu.back')} onClick={back} />
          <Button primary destructive={job.kind === 'remove'} busy={w.busy} disabled={!u.ready} label={tr({ remove: 'passwords.set.remove', recovery: 'cloud.crypt.create' }[job.kind] || 'passwords.edit.addField')} onClick={go} /></>}>
        <FormFields>
          <View style={{ gap: spacing.m }}>
            {job.kind === 'password' && !w.busy ? <><Head>{tr('passwords.set.adding.password')}</Head><NewPassword pw={pw} again={again} autoFocus onSubmit={go} onCancel={back} /></> : null}
            {job.kind === 'key' && !w.busy ? <Secret field={pin} quiet placeholder={tr('safes.ways.newPin')} onSubmit={go} onCancel={back} /> : null}
            {w.busy ? null : <Head>{tr('safes.ways.proof')}</Head>}
            {w.busy ? <Step step={w.step} idle={tr('safes.open.opening')} /> : <Unlock ways={proofs} u={u} quiet={job.kind === 'password'} autoFocus={job.kind !== 'password'} onSubmit={go} onCancel={back} />}
          </View>
        </FormFields>
        <Problem>{problem}</Problem>
      </Sheet>
    );
  }
  return (
    <Sheet title={tr('safes.ways.title', { name })} sub={tr('safes.ways.any')} icon={<StateIcon path={path} />} width={460} onClose={close} footer={<Button primary label={tr('files.close')} onClick={close} />}>
      {note ? <Note tone="warn">{note}</Note> : null}
      {!info && !failed ? <Waiting /> : null}
      {info ? (
        <View style={{ borderRadius: 8, border: `1px solid ${t.separator}`, overflow: 'hidden' }}>
          {all.map((x, i) => (
            <View key={x.id} style={{ minHeight: 40, flexDirection: 'row', alignItems: 'center', gap: spacing.m, paddingHorizontal: spacing.m, paddingVertical: 6 }}>
              {i ? <Hairline edge="top" /> : null}
              <View style={{ width: 18, alignItems: 'center' }}>{x.kind === 'key' ? <KeyGlyph color={t.accent} size={16} /> : <LockGlyph color={x.kind === 'recovery' ? t.textDim : t.accent} size={14} />}</View>
              <View style={{ flex: 1, minWidth: 0 }}>
                <Text style={{ fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>{named(x)}</Text>
                {x.kind === 'key' && x.label ? <Dim>{tr(WAY_LABEL.key)}</Dim> : null}
              </View>
              {x.kind === 'recovery' ? <Button small label={tr('safes.ways.replace')} onClick={() => start({ kind: 'recovery' })} />
                : <Button small label={tr('passwords.set.remove')} disabled={!M.canRemove(all, x.id)} onClick={() => start({ kind: 'remove', way: x })} />}
            </View>
          ))}
        </View>
      ) : null}
      {info ? (
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.s }}>
          <Button small label={tr('safes.ways.addPassword')} onClick={() => start({ kind: 'password' })} />
          <Button small label={tr('safes.ways.addKey')} onClick={() => start({ kind: 'key' })} />
        </View>
      ) : null}
      {info ? <Dim>{tr(all.filter((x) => x.kind === 'key').length === 1 ? 'safes.ways.secondKey' : 'safes.ways.last')}</Dim> : null}
      <Problem>{problem}</Problem>
    </Sheet>
  );
}

// ---- when it closes by itself ----

function WhenItCloses({ path, onClose }) {
  const t = useTheme();
  const [info, failed, patch] = useInfo(path);
  const [error, setError] = useState('');
  const o = info?.closing || M.CLOSING_DEFAULT;
  const put = (x) => { const next = { ...o, ...x }; if (safes.setClosing(path, next)) { patch({ closing: next }); setError(''); } else setError('failed'); };
  const line = (label, control, first) => (
    <View style={{ minHeight: 40, flexDirection: 'row', alignItems: 'center', gap: spacing.m, paddingHorizontal: spacing.m, paddingVertical: 6 }}>
      {first ? null : <Hairline edge="top" />}
      <Text style={{ flex: 1, fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>{label}</Text>
      {control}
    </View>
  );
  return (
    <Sheet title={tr('safes.closing.title', { name: M.safeName(path) })} icon={<StateIcon path={path} />} width={460} onClose={onClose} footer={<Button primary label={tr('files.close')} onClick={onClose} />}>
      {!info && !failed ? <Waiting /> : null}
      {info ? (
        <View style={{ borderRadius: 8, border: `1px solid ${t.separator}`, overflow: 'hidden' }}>
          {line(tr('safes.closing.signout'), <Text style={{ fontSize: typeScale.body, color: t.textDim }}>{tr('prefs.video.mode.always')}</Text>, true)}
          {line(tr('safes.closing.sleep'), <Toggle small on={o.sleep} onChange={(v) => put({ sleep: v })} accessibilityLabel={tr('safes.closing.sleep')} />)}
          {line(tr('safes.closing.lock'), <Toggle small on={o.lock} onChange={(v) => put({ lock: v })} accessibilityLabel={tr('safes.closing.lock')} />)}
          {line(tr('safes.closing.idle'), <Dropdown small width={130} value={o.idle} onChange={(v) => put({ idle: v })} options={M.IDLE_CHOICES.map((m) => [m, m ? tr('passwords.set.min', { n: m, count: m }) : tr('passwords.set.never')])} />)}
        </View>
      ) : null}
      {info ? <Dim>{tr('safes.closing.inUse')}</Dim> : null}
      <Problem>{errText(failed || error)}</Problem>
    </Sheet>
  );
}

// ---- what is shown ----
// ask: { kind: 'new', dir } | { kind: 'recovery', path, mount, code } | { kind: 'open' | 'busy' | 'ways' | 'closing', path }
// onOpened(path, mount): it is open, go there; onClosed(path): it is closed; onKnown: a new file is in the folder
// ---- made smaller ----

// A new safe beside this one, as long as what it holds (safenative.js shrink). This one is only read; and only the person deletes it, later, in Files
function MakeSmaller({ path, onClose, onMade }) {
  const t = useTheme();
  const name = M.safeName(path);
  const [info, failed] = useInfo(path);
  const ways = info?.ways || [];
  const u = useUnlock(ways);
  const w = useWork();
  const [at, setAt] = useState(null);                     // { part, done, total }
  const [made, setMade] = useState(null);
  const [size] = useState(() => { try { return fs.stat(path); } catch (e) { return null; } });
  const close = () => { if (w.busy) w.cancel(); u.clear(); onClose(); };
  const go = (way = u.way) => {
    if (w.busy || (way !== 'passwords' && !u.ready)) return;
    const to = M.smallerFile(path, tr('safes.smaller.name', { name }), (f) => { try { fs.stat(f); return true; } catch (e) { return false; } });
    const fields = way === 'passwords' ? {} : u.fields(false);
    setAt(null);
    w.run((step) => safes.shrink(path, { way, to }, fields, (what, data) => { if (what === 'progress') setAt(data); else step(what); }), (r) => { setMade(r); onMade?.(r.path); });
  };
  const error = failed || w.error;
  const part = at?.total > 0 ? Math.min(1, at.done / at.total) : null;
  if (made) {
    return (
      <Sheet title={tr('safes.smaller.done', { name: M.safeName(made.path) })} sub={shortPath(fs.parent(path))} icon={<SafeIcon size={44} />} width={460} onClose={onClose}
        footer={<Button primary label={tr('files.close')} onClick={onClose} />}>
        <View style={{ gap: spacing.s }}>
          <Row label={lead(M.safeName(made.path))}><Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{formatBytes(made.size)}</Text></Row>
          <Row label={lead(name)}><Text style={{ fontSize: typeScale.body, color: t.textDim, textAlign: 'start' }}>{formatBytes(made.was)}</Text></Row>
        </View>
        <Note>{tr('safes.smaller.keep', { name })}</Note>
      </Sheet>
    );
  }
  return (
    <Sheet title={tr('safes.smaller.title', { name })} sub={size ? tr('safes.smaller.now', { size: formatBytes(size.size), used: formatBytes(M.shownSize({ ...size, name: `${name}.safe` })) }) : ''} icon={<SafeIcon size={44} />} width={460} onClose={close}
      footer={failed ? <Button label={tr('files.close')} onClick={close} /> : (
        <>
          {info?.kept ? <Button label={tr('safes.open.withPasswords')} disabled={w.busy} onClick={() => go('passwords')} /> : null}
          {info?.kept ? <View style={{ flexGrow: 1 }} /> : null}
          <Button label={tr('files.cancel')} onClick={close} />
          <Button primary busy={w.busy} label={tr('safes.smaller.go')} disabled={!info || !u.ready} onClick={() => go()} />
        </>
      )}>
      <Dim>{tr('safes.smaller.how', { name })}</Dim>
      {!info && !failed ? <Waiting /> : null}
      {info && !w.busy ? <Unlock ways={ways} u={u} autoFocus onSubmit={() => go()} onCancel={close} /> : null}
      {w.busy && !at ? <Step step={w.step} idle={tr('safes.smaller.starting')} /> : null}
      {w.busy && at ? (
        <View accessibilityRole="progressbar" style={{ gap: 6 }}>
          <ProgressBar value={part} />
          <Dim>{tr(at.part === 'compare' ? 'safes.smaller.comparing' : 'safes.smaller.copying', { done: formatBytes(at.done), total: formatBytes(at.total) })}</Dim>
        </View>
      ) : null}
      <Problem>{errText(error)}</Problem>
    </Sheet>
  );
}

// ---- the files of a damaged one, copied out ----

function RescueFiles({ path, mounts, onClose, onMade }) {
  const t = useTheme();
  const name = M.safeName(path);
  const [info, failed] = useInfo(path);
  const ways = info?.ways || [];
  const u = useUnlock(ways);
  const w = useWork();
  // beside a safe of the home, and in the home for one on a disk that may be failing
  const [dir, setDir] = useState(() => { const p = fs.parent(path); return p === fs.home() || p.startsWith(`${fs.home()}/`) ? p : fs.home(); });
  const [picking, setPicking] = useState(false);
  const [yes, setYes] = useState(false);
  const [done, setDone] = useState(0);
  const [out, setOut] = useState(null);
  const dropping = useWork();
  // the folders shared on the network: until it is known, nothing goes anywhere. null: it couldn't be known
  const [shared, setShared] = useState(undefined);
  useEffect(() => {
    let alive = true;
    const put = (x) => { if (alive) setShared(x); };
    if (!fileshare.available() || !fileshare.live().installed) put([]);
    else fileshare.status().then((s) => put(s.shares.map((x) => x.path).filter(Boolean)), () => put(null));
    return () => { alive = false; };
  }, []);
  // only so that it is asked before the password is typed: lord-server decides, with the folder as it really is and whatever link leads to it
  const said = { cloud: 'cloud', 'share-unknown': 'unknown' }[w.error];
  const why = said || (shared === undefined ? null : M.rescuePlace({ dir, mounts, remote: fs.isRemote(dir), shared }));
  const ready = shared !== undefined && (!why || ((why === 'cloud' || why === 'unknown') && yes));
  // the window closes, or Escape: it stops, and what had come out stays and is told. The Cancel button takes that with it
  const close = () => { if (w.busy) w.cancel(); u.clear(); onClose(); };
  const cancel = () => { if (w.busy) w.discard(); u.clear(); onClose(); };
  const go = (way = u.way) => {
    if (w.busy || !ready || (way !== 'passwords' && !u.ready)) return;
    const to = M.rescueFolder(dir, tr('safes.rescue.name', { name }), (f) => { try { fs.stat(f); return true; } catch (e) { return false; } });
    const fields = way === 'passwords' ? {} : u.fields(false);
    setDone(0);
    w.run((step) => {
      const p = safes.rescue(path, { way, to, cloud: why === 'cloud' && yes, unknown: why === 'unknown' && yes }, fields, (what, data) => { if (what === 'progress') setDone(Number(data?.done) || 0); else step(what); });
      p.then(() => { if (!w.alive()) tellRescued(); }, () => {});      // nobody is looking at this sheet any more
      return p;
    }, (r) => { setOut(r); onMade?.(r.path); });
  };
  const keep = () => { safes.keepRescued(out.path); onClose(); };
  const drop = () => { if (!dropping.busy) dropping.run(() => safes.dropRescued(out.path), onClose); };
  if (out) {
    return (
      <Sheet title={tr('safes.rescue.done', { name })} sub={shortPath(out.path)} icon={<SafeIcon size={44} />} width={460} onClose={keep}
        footer={<><Button label={tr('safes.rescue.delete')} busy={dropping.busy} onClick={drop} /><View style={{ flexGrow: 1 }} /><Button label={tr('files.close')} disabled={dropping.busy} onClick={keep} /><Button primary disabled={dropping.busy} label={tr('safes.rescue.show')} onClick={() => { keep(); wm.open('files', { new: true, args: { path: out.path, nonce: Date.now() } }); }} /></>}>
        <View style={{ gap: spacing.s }}>
          <Row label={tr('safes.rescue.files')}><Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{formatNumber(out.files)}</Text></Row>
          <Row label={tr('safes.rescue.unread')}><Text style={{ fontSize: typeScale.body, fontWeight: 600, color: out.unread ? '#ff9f0a' : t.text, textAlign: 'start' }}>{formatNumber(out.unread)}</Text></Row>
        </View>
        {out.how !== 'all' ? <Note tone="warn">{tr(out.how === 'space' ? 'safes.rescue.space' : 'safes.rescue.early')}</Note> : null}
        <Note tone="warn">{tr('safes.rescue.doubt')}</Note>
        <Note tone="warn">{tr('safes.rescue.plain', { folder: shortPath(out.path) })}</Note>
        <Problem>{errText(dropping.error)}</Problem>
      </Sheet>
    );
  }
  return (
    <Sheet title={tr('safes.rescue.title', { name })} sub={shortPath(fs.parent(path))} icon={<SafeIcon size={44} />} width={460} onClose={close}
      over={picking ? <FilePicker mode="folder" title={tr('safes.rescue.where')} start={dir} finalPick onClose={() => setPicking(false)} onPick={(p) => { setPicking(false); setYes(false); w.clear(); setDir(Array.isArray(p) ? p[0] : p); }} /> : null}
      footer={failed ? <Button label={tr('files.close')} onClick={close} /> : (
        <>
          {info?.kept ? <Button label={tr('safes.open.withPasswords')} disabled={w.busy || !ready} onClick={() => go('passwords')} /> : null}
          {info?.kept ? <View style={{ flexGrow: 1 }} /> : null}
          <Button label={tr('files.cancel')} onClick={cancel} />
          <Button primary busy={w.busy} label={tr('safes.rescue.go')} disabled={!info || !u.ready || !ready} onClick={() => go()} />
        </>
      )}>
      <Dim>{tr('safes.rescue.why')}</Dim>
      {!w.busy ? (
        <Row label={tr('safes.rescue.where')}>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>
            <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.body, color: t.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{shortPath(dir)}</Text>
            <Button small label={tr('safes.new.change')} onClick={() => setPicking(true)} />
          </View>
        </Row>
      ) : null}
      {(why === 'cloud' || why === 'unknown') && !w.busy ? <Checkbox checked={yes} onChange={setYes} label={tr(`safes.rescue.${why}`)} /> : null}
      {!info && !failed ? <Waiting /> : null}
      {info && !w.busy ? <Unlock ways={ways} u={u} autoFocus onSubmit={() => go()} onCancel={close} /> : null}
      {w.busy ? <Step step={w.step} idle={done ? tr('safes.rescue.copied', { size: formatBytes(done) }) : tr('safes.rescue.checking')} /> : null}
      <Problem>{why === 'inside' || why === 'shared' ? (why === 'shared' ? errText('shared') : tr('safes.rescue.not.inside')) : said ? '' : errText(failed || w.error)}</Problem>
    </Sheet>
  );
}

export function SafeSheets({ ask, onAsk, onOpened, onClosed, onMade }) {
  const map = useSafes();
  if (!ask) return null;
  const close = () => onAsk(null);
  const mounts = Object.keys(map).filter((p) => M.isOpenState(map[p])).map((p) => map[p].mount);
  switch (ask.kind) {
    case 'new': return <NewSafe dir={ask.dir} mounts={mounts} onClose={close} onMade={(r) => { onMade(r.path); onAsk({ kind: 'recovery', ...r }); }} />;
    case 'recovery': return <RecoveryKey key={ask.code} path={ask.path} mount={ask.mount} code={ask.code} left={ask.left || ''} onDone={() => { onAsk(null); if (ask.mount) onOpened(ask.path, ask.mount); }} />;
    case 'open': return <OpenSafe key={ask.path} path={ask.path} onClose={close} onOpened={(p, m) => { onAsk(null); onOpened(p, m); }} onRescue={(p) => onAsk({ kind: 'rescue', path: p })} />;
    case 'rescue': return <RescueFiles key={ask.path} path={ask.path} mounts={mounts} onClose={close} onMade={onMade} />;
    case 'busy': return <BusySafe key={ask.path} path={ask.path} onClose={close} onClosed={(p) => { onAsk(null); onClosed(p); }} />;
    case 'ways': return <WaysToOpen key={ask.path} path={ask.path} onClose={close} onRecovery={(path, r) => onAsk({ kind: 'recovery', path, code: r.recovery, left: r.left, mount: '' })} />;
    case 'smaller': return !safesGrow() ? null : <MakeSmaller key={ask.path} path={ask.path} onClose={close} onMade={onMade} />;
    case 'closing': return <WhenItCloses key={ask.path} path={ask.path} onClose={close} />;
    default: return null;
  }
}

// The menu of a safe, for its file and for its row in the sidebar. Everything that opens it, closes it or changes how it
// opens is the person's (handsDeny 'never').
export function safeMenu(path, open, a) {
  const own = (label, onClick) => ({ label, onClick, handsDeny: 'never' });
  return [
    open ? own(tr('safes.menu.close'), () => a.close(path)) : null,
    own(tr('safes.menu.ways'), () => a.ask({ kind: 'ways', path })),
    own(tr('safes.menu.closing'), () => a.ask({ kind: 'closing', path })),
    open || !safesGrow() ? null : own(tr('safes.menu.smaller'), () => a.ask({ kind: 'smaller', path })),
  ].filter(Boolean);
}

// What the Passwords app asked for (safe.js askSafe), drawn by the desktop over everything, with its lists over it too
export function SafePrompt() {
  const ask = useStore(safeAsked);
  const tokens = useStore(shellTokens);                   // the theme's: this is drawn outside its tree
  const put = (a) => safeAsked.set(a);
  // Close and Show in Files have no sheet of their own: done here, once per request
  useEffect(() => {
    if (!ask || !safesAvailable()) return;
    if (ask.kind === 'show') {
      put(null);
      const at = safes.mountOf(ask.path);
      if (at) wm.open('files', { new: true, args: { path: at, nonce: Date.now() } });
    } else if (ask.kind === 'close') {
      put(null);
      safes.close(ask.path).catch((e) => {
        if (e.code === 'busy') put({ kind: 'busy', path: ask.path });
        else if (M.errorKey(e.code)) notify({ app: 'files', title: M.safeName(ask.path), body: tr(M.errorKey(e.code)) });
      });
    }
  }, [ask]);
  if (!ask || !safesAvailable() || ask.kind === 'show' || ask.kind === 'close') return null;
  return (
    <ThemeContext.Provider value={tokens || DEFAULT_TOKENS}><OnDesktop.Provider value>
      <OverlayLayer.Provider value="modal">
        <SafeSheets ask={ask} onAsk={put} onMade={() => {}} onClosed={() => {}} onOpened={(p, mount) => { if (mount) wm.open('files', { new: true, args: { path: mount, nonce: Date.now() } }); }} />
      </OverlayLayer.Provider>
    </OnDesktop.Provider></ThemeContext.Provider>
  );
}
