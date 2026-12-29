// Settings → Sharing → Folder sharing (GitHub #528; docs/FOLDER-SHARING.md): folders other computers open over SMB with a
// sharing password. Administrators only, handled as remote login (SSH) is: the package engine's own pkg-install brings
// Samba the first time, and the closed fileshare-* actions do the rest. The page is out of reach of every AI agent at any
// level (NEVER_SETTINGS), and the actions are the person's only.
import {
  View, Text, Button, Toggle, Segmented, TextInput, PasswordField, usePassword, samePasswords, useTheme, useLocale, admin, statusText, spacing, typeScale, FilePicker, fs, WindowSheet,
  fileshare, FS,
} from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { Section, SettingRow, Note, Message, tint } from './ui.jsx';

const PACKAGE = 'samba';
// why a folder that was shared is left out now, in the words of the refusal to share it; the rest: moved, replaced or gone
const WHY = { protected: 'folderProtected', vault: 'folderVault', fs: 'folderFs', owner: 'folderOwner', home: 'folderHome' };

function peopleHere() {
  try { return typeof lord.users === 'undefined' ? [] : lord.users.list().users || []; } catch (e) { return []; }
}

const Box = ({ children }) => <View style={{ marginVertical: spacing.s, padding: spacing.m, gap: spacing.s, borderRadius: 8, backgroundColor: 'rgba(10,132,255,0.10)' }}>{children}</View>;

function Line({ children }) {
  const t = useTheme();
  return <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start', lineHeight: 1.4 }}>{children}</Text>;
}

// a label over a value that is copied by hand: an address or a user name, always left to right
function Copyable({ label, values }) {
  const t = useTheme();
  if (!values.length) return null;
  return (
    <View style={{ gap: 2 }}>
      <Line>{label}</Line>
      {values.map((v) => <Text key={v} style={{ fontSize: typeScale.headline, fontWeight: 600, color: t.accent, fontFamily: 'monospace', direction: 'ltr', textAlign: 'start' }}>{v}</Text>)}
    </View>
  );
}

// a folder being shared or changed: its name on the network and who may do what
function FolderForm({ draft, people, busy, onCancel, onSave }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [name, setName] = useState(draft.name);
  const [access, setAccess] = useState(draft.access);
  const [who, setWho] = useState(draft.people);
  const good = FS.nameOk(name);
  return (
    <Box>
      <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text, direction: 'ltr', textAlign: 'start' }}>{FS.tidyPath(draft.path, fs.home())}</Text>
      <Line>{tr('settings.sharing.fs.name')}</Line>
      {/* a folder's name on the network is its key: a share that exists keeps it (stop sharing it and share it again) */}
      {draft.exists ? <Text style={{ fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>{name}</Text>
        : <TextInput spellCheck={false} value={name} onChange={(v) => setName(v.slice(0, 64))} />}
      {!good && name ? <Text style={{ fontSize: typeScale.caption, color: tint.error, textAlign: 'start' }}>{tr('errors.fileshare.badName')}</Text> : null}
      <SettingRow label={tr('settings.sharing.fs.you')}>
        <Segmented small value={access} onChange={setAccess} options={[['ro', tr('settings.sharing.fs.readOnly')], ['rw', tr('settings.sharing.fs.readWrite')]]} />
      </SettingRow>
      {people.map((u) => (
        <SettingRow key={u.name} label={u.full || u.name}>
          <Segmented small value={who[u.name] || 'no'} onChange={(v) => setWho({ ...who, [u.name]: v })}
            options={[['no', tr('settings.sharing.fs.noAccess')], ['ro', tr('settings.sharing.fs.readOnly')], ['rw', tr('settings.sharing.fs.readWrite')]]} />
        </SettingRow>
      ))}
      <Line>{tr('settings.sharing.fs.everything')}</Line>
      <View style={{ flexDirection: 'row', gap: spacing.s, justifyContent: 'flex-end' }}>
        <Button small label={tr('settings.sharing.root.cancel')} onClick={onCancel} />
        <Button small primary label={tr(draft.exists ? 'settings.sharing.save' : 'settings.sharing.fs.share')} disabled={busy || !good}
          onClick={() => onSave({ name, path: draft.path, access, people: who })} />
      </View>
    </Box>
  );
}

// a person's sharing password. Typed into secret fields when it can be: lord-server compares the two and puts the request
// together, and this code never holds them (docs/TEXT-INPUT-SECRET.md)
function PasswordForm({ user, busy, onCancel, onSave }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const pw = usePassword();
  const again = usePassword();
  const [bad, setBad] = useState(null);
  const save = () => {
    if (busy || !pw.filled) return;
    if (!samePasswords(pw, again)) { setBad(tr('settings.sharing.root.mismatch')); return; }
    setBad(null);
    const req = pw.native ? fileshare.setPassword(user, pw.take(), again.take()) : fileshare.setPasswordText(user, pw.text);
    pw.clear();
    again.clear();
    onSave(req);
  };
  return (
    <Box>
      <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('settings.sharing.fs.passwordFor', { name: user })}</Text>
      <Line>{tr('settings.sharing.fs.passwordHint', { count: FS.PASSWORD_MIN })}</Line>
      <PasswordField field={pw} autoFocus placeholder={tr('settings.sharing.fs.password')} />
      <PasswordField field={again} placeholder={tr('settings.sharing.root.repeatPassword')} onSubmit={save} />
      {bad ? <Text style={{ fontSize: typeScale.caption, color: tint.error, textAlign: 'start' }}>{bad}</Text> : null}
      <View style={{ flexDirection: 'row', gap: spacing.s, justifyContent: 'flex-end' }}>
        <Button small label={tr('settings.sharing.root.cancel')} onClick={onCancel} />
        <Button small primary label={tr('settings.sharing.save')} disabled={busy || !pw.filled} onClick={save} />
      </View>
    </Box>
  );
}

// view: the row of Sharing's menu it is under: 'folders' (the switch, the folders, the devices) or 'passwords'. While there
// is no password to set yet, 'passwords' shows the switch too.
export function FolderSharingSection({ view = 'folders', isAdmin, ips, user, hostname }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [live, setLive] = useState(() => fileshare.live());      // read without root: installed, on, who is connected
  const [st, setSt] = useState(FS.EMPTY);                        // root's: the folders and who has a password
  const [busy, setBusy] = useState(null);                        // null, 'install' or 'apply'
  const [msg, setMsg] = useState(null);
  const [turning, setTurning] = useState(false);                 // on its way to on: what is missing is asked in order
  const [picking, setPicking] = useState(false);
  const [draft, setDraft] = useState(null);
  const [pwFor, setPwFor] = useState(null);
  const [removing, setRemoving] = useState(false);
  useEffect(() => { const id = setInterval(() => setLive(fileshare.live()), 2000); return () => clearInterval(id); }, []);
  const load = () => (isAdmin ? fileshare.status().then((s) => { setSt(s); setLive(fileshare.live()); return s; }, () => FS.EMPTY) : Promise.resolve(FS.EMPTY));
  useEffect(() => { load(); }, [isAdmin, live.on]);
  if (!fileshare.available()) return null;

  const fail = (e) => { setMsg({ ok: false, text: e.message }); setTurning(false); };
  const cancel = () => { setTurning(false); setPicking(false); setDraft(null); setPwFor(null); setRemoving(false); };
  const doing = (what, fn) => {
    setBusy(what);
    setMsg(null);
    return fn().finally(() => setBusy(null));
  };
  // turning it on: Samba, a folder, a password, and then on. Each step that needs the person stops here, and comes back
  const goOn = async (s) => {
    const need = FS.missing(s, user);
    if (need === 'install') {
      await doing('install', async () => {
        await admin.run('fileshare-prepare');
        await admin.run('pkg-install', PACKAGE).catch((e) => {
          if (e.code !== 'pkg.noIndex') throw e;                 // no package lists yet (fresh install): fetch them once
          return admin.run('pkg-update').then(() => admin.run('pkg-install', PACKAGE));
        });
      });
      return goOn(await load());
    }
    if (need === 'folder') { setPicking(true); return null; }
    if (need === 'password') { setPwFor(user); return null; }
    setTurning(false);
    // again after an update or somebody's cleaning: the masks over Debian's own Samba must be there
    const ok = await doing('apply', () => admin.run('fileshare-prepare').then(() => admin.run('fileshare-set', 'on')));
    setMsg({ ok: true, text: statusText(ok) });
    return load();
  };
  const turn = (on) => {
    if (busy || !isAdmin) return;
    cancel();
    setMsg(null);
    if (on) { setTurning(true); load().then(goOn).catch(fail).finally(load); return; }
    doing('apply', () => admin.run('fileshare-set', 'off')).then((ok) => setMsg({ ok: true, text: statusText(ok) }), fail).finally(load);
  };
  // a request of the page's: its answer is shown, and turning on goes on from there
  const act = (fn) => doing('apply', fn).then((ok) => {
    setMsg({ ok: true, text: statusText(ok) });
    return load().then((s) => (turning ? goOn(s) : s));
  }).catch(fail).finally(load);
  const saveFolder = (f) => { setDraft(null); act(() => admin.run('fileshare-folder', FS.folderArg(f))); };
  const savePassword = (req) => { setPwFor(null); act(() => req); };
  const removeAll = () => {
    setRemoving(false);
    doing('apply', async () => {
      await admin.run('fileshare-set', 'off');
      if (fileshare.live().installed) await admin.run('pkg-remove', `${PACKAGE} --purge`);
      return admin.run('fileshare-remove');
    }).then((ok) => setMsg({ ok: true, text: statusText(ok) }), fail).finally(load);
  };

  const on = live.on || turning;
  const paused = FS.pausedBy(live);
  const users = peopleHere();
  const others = FS.others(users, user);
  const named = [{ name: user }, ...others].filter((u) => u.name);
  const at = FS.addresses(ips, hostname);
  const hint = busy === 'install' ? tr('settings.sharing.fs.installing') : busy ? tr('settings.sharing.working')
    : tr(live.installed ? 'settings.sharing.fs.hint' : 'settings.sharing.fs.hintInstall');
  const shows = isAdmin && (live.on || st.shares.length > 0 || turning);
  const main = view === 'folders' || !shows || !live.installed;
  const accessText = (s) => [tr(s.access === 'rw' ? 'settings.sharing.fs.readWrite' : 'settings.sharing.fs.readOnly'), ...Object.keys(s.people)].join(' · ');
  return (
    <>
      {main ? <Section title={tr('settings.sharing.fs.title')} footer={tr('settings.sharing.fs.footer')}>
        <SettingRow label={tr('settings.sharing.fs.toggle')} hint={hint}>
          <Toggle small pending on={on} onChange={turn} />
        </SettingRow>
        {live.on ? (
          <View style={{ paddingVertical: spacing.m, gap: spacing.s }}>
            <Copyable label="Windows" values={at.windows} />
            <Copyable label="macOS · Linux" values={at.others} />
            <Copyable label={tr('settings.sharing.turnUser')} values={user ? [user] : []} />
            {!ips.length && <Line>{tr('settings.sharing.noLan')}</Line>}
          </View>
        ) : null}
        {draft ? <FolderForm key={draft.path} draft={draft} people={others} busy={!!busy} onCancel={cancel} onSave={saveFolder} /> : null}
        {pwFor ? <PasswordForm key={pwFor} user={pwFor} busy={!!busy} onCancel={cancel} onSave={savePassword} /> : null}
      </Section> : null}
      {paused ? (
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.m }}>
          <Note tone="warn" style={{ flex: 1 }}>{`${paused.name ? tr('settings.sharing.fs.pausedOn', { name: paused.name }) : tr('settings.sharing.fs.paused')} ${tr('settings.sharing.fs.pausesElsewhere')}`}</Note>
          {isAdmin ? <Button small label={tr('settings.sharing.fs.shareHere')} disabled={!!busy} onClick={() => act(() => admin.run('fileshare-set', FS.onArg(paused)))} /> : null}
        </View>
      ) : null}
      {live.on && !live.listening && !paused && !busy && (!live.net || live.net.here) && <Note tone="warn">{tr('settings.sharing.fs.notRunning')}</Note>}
      <Message msg={msg} />
      {shows && view === 'folders' ? (
        <Section title={tr('settings.sharing.fs.folders')}>
          {!st.shares.length ? <SettingRow label={tr('settings.sharing.listEmpty')} labelStyle={{ color: t.textDim }} /> : null}
          {st.shares.map((s) => (
            <SettingRow key={s.name} label={s.name}
              hint={s.mine ? (s.state === 'ok' ? `${FS.tidyPath(s.path, fs.home())}\n${accessText(s)}` : `${FS.tidyPath(s.path, fs.home())}\n${tr(WHY[s.state] ? `errors.fileshare.${WHY[s.state]}` : 'settings.sharing.fs.unavailable')}`)
                : tr('settings.sharing.fs.sharedBy', { name: s.owner })}>
              {s.mine ? <Button small label={tr('settings.sharing.fs.change')} disabled={!!busy} onClick={() => { cancel(); setDraft({ ...s, exists: true }); }} /> : null}
              {s.mine ? <Button small label={tr('settings.sharing.fs.stop')} disabled={!!busy} onClick={() => act(() => admin.run('fileshare-folder', `remove\n${s.name}`))} /> : null}
            </SettingRow>
          ))}
          <SettingRow label="">
            <Button small label={tr('settings.sharing.fs.add')} disabled={!!busy} onClick={() => { cancel(); setPicking(true); }} />
          </SettingRow>
        </Section>
      ) : null}
      {shows && live.installed && view === 'passwords' ? (
        <Section title={tr('settings.sharing.fs.passwords')} footer={tr('settings.sharing.fs.passwordsFooter')}>
          {!main && pwFor ? <PasswordForm key={pwFor} user={pwFor} busy={!!busy} onCancel={cancel} onSave={savePassword} /> : null}
          {named.map((u) => (
            <SettingRow key={u.name} label={u.full || u.name} hint={tr(st.passwords.includes(u.name) ? 'settings.sharing.fs.passwordSet' : 'settings.sharing.fs.passwordUnset')}>
              {st.passwords.includes(u.name) ? <Button small label={tr('settings.sharing.remove')} disabled={!!busy} onClick={() => act(() => admin.run('fileshare-password', `remove\n${u.name}`))} /> : null}
              <Button small label={tr('settings.sharing.root.setPassword')} disabled={!!busy} onClick={() => { cancel(); setPwFor(u.name); }} />
            </SettingRow>
          ))}
        </Section>
      ) : null}
      {shows && live.installed && view === 'folders' ? (
        <Section>
          <SettingRow wrap label={tr('settings.sharing.fs.devices')} hint={tr(st.devices === 'older' ? 'settings.sharing.fs.olderHint' : 'settings.sharing.fs.recentHint')}>
            <Segmented small value={st.devices} onChange={(v) => !busy && v !== st.devices && act(() => admin.run('fileshare-devices', v))}
              options={[['recent', tr('settings.sharing.fs.recent')], ['older', tr('settings.sharing.fs.older')]]} />
          </SettingRow>
          <SettingRow label={tr('settings.sharing.connected')} hint={live.clients.length ? live.clients.join(', ') : tr('settings.sharing.nobody')} />
          {removing ? (
            <Box>
              <Text style={{ fontSize: typeScale.callout, color: t.text, textAlign: 'start', lineHeight: 1.4 }}>{tr('settings.sharing.fs.removeConfirm')}</Text>
              <View style={{ flexDirection: 'row', gap: spacing.s, justifyContent: 'flex-end' }}>
                <Button small label={tr('settings.sharing.root.cancel')} onClick={() => setRemoving(false)} />
                <Button small destructive label={tr('settings.sharing.remove')} disabled={!!busy} onClick={removeAll} />
              </View>
            </Box>
          ) : <SettingRow label=""><Button small label={tr('settings.sharing.fs.removeAll')} disabled={!!busy} onClick={() => { cancel(); setRemoving(true); }} /></SettingRow>}
        </Section>
      ) : null}
      {picking ? (
        <WindowSheet>
          <View style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }}>
            <FilePicker mode="folder" start={fs.home()} cloud={false} title={tr('settings.sharing.fs.pick')} onClose={cancel}
              onPick={(p) => { setPicking(false); const path = [].concat(p)[0]; setDraft({ path, name: FS.nameFor(path, st.shares.map((s) => s.name)), access: 'rw', people: {}, exists: false }); }} />
          </View>
        </WindowSheet>
      ) : null}
    </>
  );
}
