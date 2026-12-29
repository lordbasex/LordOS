// safesheets.jsx — the sheets for safes (docs/ENCRYPTED-DISKS.md sections 4 and 5): a new one, its recovery key, opening
// it, the program that keeps it open, a smaller copy and the files of a damaged one. How it opens and when it closes are in its settings
// (apps/safe-settings, docs/SAFE-SETTINGS.md). Files draws them over its window
// (<SafeSheets>); what the Passwords app asks for is drawn by the desktop itself (<SafePrompt />, mounted by startShell):
// Passwords is an isolated app, and no password, recovery key or security key of a safe passes through it. None of it
// shows without lord.safe (safe.js safesAvailable). The rules are safemodel.js's.
//
// Every sheet is the person's alone at every Hands level (handsDeny 'never', docs/HANDS.md), as Passwords' window is.
// Their fields and shared pieces: safeparts.jsx.
import { createContext, useContext, useEffect, useRef, useState } from 'react';
import { View, Text, addListener, mainBox } from '@lordos/runtime';
import { Button, TextInput, ScrollView, FormFields } from './components.jsx';
import { Checkbox, Dropdown, Hairline, ProgressBar, spacing, typeScale } from './controls.jsx';
import { usePassword, samePasswords } from './passwordfield.jsx';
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
import { safes, safesAvailable, useSafes, safeAsked, oweRecovery, recoveryNoted, tellRescued, openSafeSettings } from './safe.js';
import { safesGrow } from './safenative.js';
import * as M from './safemodel.js';
import { RED, errText, lead, shortPath, Dim, Head, Problem, Note, Secret, NewPassword, useUnlock, Unlock, Step, useWork, useInfo, Waiting } from './safeparts.jsx';
import { SafeIcon } from './fileglyphs.jsx';

const LABEL_W = 112;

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

// ---- what is shown ----
// ask: { kind: 'new', dir } | { kind: 'recovery', path, mount, code } | { kind: 'open' | 'busy' | 'smaller' | 'rescue', path }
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
    case 'smaller': return !safesGrow() ? null : <MakeSmaller key={ask.path} path={ask.path} onClose={close} onMade={onMade} />;
    default: return null;
  }
}

// The menu of a safe, for its file and for its row in the sidebar. Everything that opens it, closes it or changes how it
// opens is the person's (handsDeny 'never').
export function safeMenu(path, open, a) {
  const own = (label, onClick) => ({ label, onClick, handsDeny: 'never' });
  return [
    open ? own(tr('safes.menu.close'), () => a.close(path)) : null,
    own(tr('safes.menu.settings'), () => openSafeSettings(path)),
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
