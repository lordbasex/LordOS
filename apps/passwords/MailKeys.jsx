// MailKeys.jsx — Passwords → System → Mail keys (docs/MAIL-SIGN-ENCRYPT.md): Mail's OpenPGP and S/MIME keys. The private key
// never leaves lord-vault: it is shown only as ••••, with no Show or Copy. What the person can do here, and only here
// (the Passwords app is a person-only window): copy the public key, export an encrypted backup with a passphrase typed
// here, revoke a key, and import a key file (.asc, .p12) with its passphrase. The vault hands the key and the passphrase
// to lord-mailpriv, the sandboxed helper that reads and writes those formats; nothing else ever sees them.
import { View, Text, useTheme, Button, PasswordField, usePassword, samePasswords, Segmented, t, formatDate } from '@lordos/sdk';
import { useState } from 'react';
import { req, reqSecret, PLAIN, copyText, toast, errorText } from './api.js';
import { Sheet, Hint, Warning, FilePicker, Group, Label, RED, fileReq } from './ui.jsx';

const DAY = 86400;

const mk = (e) => {
  try { return (typeof e.x === 'string' ? JSON.parse(e.x) : e.x)?.mk || null; } catch (x) { return null; }
};

export const isMailKey = (e) => e && e.cat === 'mailkeys' && !!mk(e);

// lord-vault's and lord-mailpriv's reasons, in words
function keyError(code) {
  const known = ['bad-pass', 'need-pass', 'malformed', 'unsupported', 'bad-key', 'locked', 'helper', 'busy', 'write'];
  if (code === 'key-lost') return t('passwords.mailkeys.lost');
  return known.includes(code) ? t(`passwords.mailkeys.err.${code}`) : errorText(code);
}

// what Mail's key shows besides its fields: expiry, the private key's line, and its actions
// A key without its private part: LordOS 0.8.10-beta to 0.8.10.3-beta wrote the vault without it (vault/vmodel.c). What it can
// still do is said, and nothing that needs the private part is offered: no dots, no copy to export, and no revocation, which
// is a signature made with it. Nor its public key: whoever got it would write what nobody can open.
function LostPanel({ m, trash, onGone }) {
  const [imp, setImp] = useState(false);
  if (trash) return <Warning>{t('passwords.mailkeys.lost')}</Warning>;
  return (
    <View style={{ gap: 12 }}>
      <Warning>{t('passwords.mailkeys.lost')}</Warning>
      <Hint>{t(m.kind === 'smime' ? 'passwords.mailkeys.lostFixSmime' : 'passwords.mailkeys.lostFix')}</Hint>
      <View style={{ flexDirection: 'row', gap: 8, flexWrap: 'wrap' }}>
        <Button small primary handsDeny label={t('passwords.mailkeys.import')} onClick={() => setImp(true)} />
      </View>
      {m.kind === 'smime' ? null : <Hint>{t('passwords.mailkeys.lostRevoke')}</Hint>}
      {imp ? <MailKeyImportSheet kind={m.kind} onClose={() => setImp(false)} onDone={onGone} /> : null}
    </View>
  );
}

export function MailKeyPanel({ e, onChanged, onGone }) {
  const th = useTheme();
  const m = mk(e) || {};
  const [sheet, setSheet] = useState(null);
  const now = Date.now() / 1000;
  const left = m.expires ? Math.floor((m.expires - now) / DAY) : null;
  const pub = e.f.find((f) => f.k === 'public_key')?.v || '';
  if (e.f.find((f) => f.k === 'private_key')?.has === false) return <LostPanel m={m} trash={!!e.trash} onGone={onGone} />;
  return (
    <View style={{ gap: 12 }}>
      {m.revoked ? <Warning>{t('passwords.mailkeys.revokedNote')}</Warning> : null}
      {!m.revoked && left != null && left <= 30 ? <Warning tone="orange">{left <= 0 ? t('passwords.mailkeys.expired') : t('passwords.mailkeys.expiresSoon', { date: formatDate(new Date(m.expires * 1000)) })}</Warning> : null}
      <Group>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingVertical: 8 }}>
          <View style={{ flex: 1, gap: 2 }}>
            <Label>{t('passwords.mailkeys.private')}</Label>
            <Text style={{ fontSize: 12, color: th.textDim }}>{t('passwords.mailkeys.privateHint')}</Text>
          </View>
          <Text style={{ fontSize: 13, fontFamily: 'monospace', color: th.textDim, direction: 'ltr' }}>••••••••••</Text>
        </View>
      </Group>
      <View style={{ flexDirection: 'row', gap: 8, flexWrap: 'wrap' }}>
        <Button small label={t('passwords.mailkeys.copyPublic')} disabled={!pub} onClick={() => copyText(pub, t('passwords.mailkeys.public'))} />
        {!m.revoked ? <Button small handsDeny label={t('passwords.mailkeys.backup')} onClick={() => setSheet('backup')} /> : null}
        {!m.revoked && !e.trash ? <Button small destructive handsDeny label={t('passwords.mailkeys.revoke')} onClick={() => setSheet('revoke')} /> : null}
      </View>
      <Text style={{ fontSize: 12, color: th.textDim }}>{t('passwords.mailkeys.backupHint')}</Text>
      {sheet === 'backup' ? <BackupSheet e={e} kind={m.kind} onClose={() => setSheet(null)} /> : null}
      {sheet === 'revoke' ? <RevokeSheet e={e} kind={m.kind} onClose={() => setSheet(null)} onDone={onChanged} /> : null}
    </View>
  );
}

function BackupSheet({ e, kind, onClose }) {
  // the passphrase and its repeat: secret fields in the app's own process (docs/TEXT-INPUT-SECRET.md "Isolated apps")
  const p1 = usePassword(PLAIN), p2 = usePassword(PLAIN);
  const [picking, setPicking] = useState(false);
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState('');
  const same = samePasswords(p1, p2);
  const ok = p1.chars >= 8 && same;
  // the copy is made first and its file chosen after: choosing a file creates it, or empties the copy that was there, so a
  // backup that can't be made must fail before
  const fail = (x) => { setErr(x.code === 'mismatch' ? t('passwords.mailkeys.passDiffer') : keyError(x.code)); p1.clear(); p2.clear(); setBusy(false); };
  const make = async () => {
    setBusy(true); setErr('');
    try {
      if (p1.native) await reqSecret('vault.mailkey-backup', { pass: p1.take(), repeat: p2.take() }, { eid: e.id });
      else await req('mailkey-backup', { eid: e.id, pass: p1.text });
      setPicking(true);
    } catch (x) { fail(x); }
  };
  const go = async (path) => {
    setPicking(false);
    try {
      await req('mailkey-backup', { eid: e.id, made: true }, fileReq([path, 'w']));
      toast(t('passwords.mailkeys.backupDone')); onClose();
    } catch (x) { fail(x); }
  };
  // no file chosen: nothing was written, and the passphrase is asked for again
  const none = () => { setPicking(false); p1.clear(); p2.clear(); setBusy(false); };
  return (
    <Sheet title={t('passwords.mailkeys.backup')} onClose={onClose} width={480} footer={[
      <Button key="c" label={t('passwords.cancel')} onClick={onClose} />,
      <Button key="g" primary final disabled={!ok || busy} label={t('passwords.mailkeys.backupButton')} onClick={make} />]}>
      <Hint>{t('passwords.mailkeys.backupSheetHint')}</Hint>
      <PasswordField field={p1} autoFocus placeholder={t('passwords.mailkeys.newPass')} />
      <PasswordField field={p2} placeholder={t('passwords.mailkeys.repeatPass')} />
      {p1.filled && p1.chars < 8 ? <Text style={{ fontSize: 12, color: RED }}>{t('passwords.mailkeys.passShort')}</Text> : null}
      {p2.filled && !same ? <Text style={{ fontSize: 12, color: RED }}>{t('passwords.mailkeys.passDiffer')}</Text> : null}
      {err ? <Text style={{ fontSize: 12, color: RED }}>{err}</Text> : null}
      {picking && <FilePicker save suggest={kind === 'smime' ? 'mail-key-backup.p12' : 'mail-key-backup.asc'} title={t('passwords.mailkeys.backup')} onClose={none} onPick={go} />}
    </Sheet>
  );
}

function RevokeSheet({ e, kind, onClose, onDone }) {
  const [busy, setBusy] = useState(false);
  const [rev, setRev] = useState('');
  const [err, setErr] = useState('');
  const go = async () => {
    setBusy(true); setErr('');
    try { const r = await req('mailkey-revoke', { eid: e.id }); if (r.revocation) setRev(r.revocation); else { onDone?.(); onClose(); } }
    catch (x) { setErr(keyError(x.code)); }
    setBusy(false);
  };
  return (
    <Sheet title={t('passwords.mailkeys.revoke')} onClose={() => { if (rev) onDone?.(); onClose(); }} width={500} footer={rev ? [
      <Button key="cp" label={t('passwords.mailkeys.copyRevocation')} onClick={() => copyText(rev, t('passwords.mailkeys.revocation'))} />,
      <Button key="ok" primary label={t('passwords.done')} onClick={() => { onDone?.(); onClose(); }} />] : [
      <Button key="c" label={t('passwords.cancel')} onClick={onClose} />,
      <Button key="r" destructive final disabled={busy} label={t('passwords.mailkeys.revokeButton')} onClick={go} />]}>
      {rev ? <Hint>{t('passwords.mailkeys.revokedShare')}</Hint>
        : <Warning>{kind === 'smime' ? t('passwords.mailkeys.revokeSmime') : t('passwords.mailkeys.revokeWarn')}</Warning>}
      {err ? <Text style={{ fontSize: 12, color: RED }}>{err}</Text> : null}
    </Sheet>
  );
}

// Import a key file: the file and the passphrase go to lord-mailpriv through the vault; the bare key is stored
export function MailKeyImportSheet({ onClose, onDone, kind: first }) {
  const [kind, setKind] = useState(first === 'smime' ? 'smime' : 'pgp');
  const pass = usePassword(PLAIN);
  const [picking, setPicking] = useState(false);
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState('');
  const go = async (path) => {
    setPicking(false); setBusy(true); setErr('');
    try {
      // a key file without a passphrase has no field to read: the request goes with an empty one, as before
      if (pass.native && pass.filled) await reqSecret('vault.mailkey-import', { pass: pass.take() }, { kind }, fileReq([path, 'r']));
      else await req('mailkey-import', { kind, pass: pass.text }, fileReq([path, 'r']));
      toast(t('passwords.mailkeys.imported')); onClose(); onDone?.();
    } catch (x) { setErr(keyError(x.code)); pass.clear(); }
    setBusy(false);
  };
  return (
    <Sheet title={t('passwords.mailkeys.import')} onClose={onClose} width={480} footer={[
      <Button key="c" label={t('passwords.cancel')} onClick={onClose} />,
      <Button key="g" primary final disabled={busy} label={t('passwords.mailkeys.chooseFile')} onClick={() => setPicking(true)} />]}>
      <Segmented appearance="neutral" fill value={kind} onChange={setKind} options={[['pgp', t('passwords.mailkeys.kindPgp')], ['smime', t('passwords.mailkeys.kindSmime')]]} />
      <Hint>{t('passwords.mailkeys.importHint')}</Hint>
      <PasswordField field={pass} placeholder={t('passwords.mailkeys.filePass')} />
      {err ? <Text style={{ fontSize: 12, color: RED }}>{err}</Text> : null}
      {picking && <FilePicker title={t('passwords.mailkeys.import')} onClose={() => setPicking(false)} onPick={go} />}
    </Sheet>
  );
}

