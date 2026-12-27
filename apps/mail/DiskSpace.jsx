// DiskSpace.jsx — Mail's Settings → Disk Space (GitHub #449): what each mail account takes on this computer, then each of
// its folders, the biggest first. lord-maild's "disk-use" looks at the sizes of its own cache (server/src/mail/diskuse.c);
// nothing is changed from here, and it isn't what the mailbox takes on the server.
import { View, Text, useTheme, useStore, t, Button, GroupBox, FormRow, Spinner, mailConfig, mailStatus, mailRequest, accountNames, formatBytes, formatNumber } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { diskRows } from './caremodel.js';
import { folderName } from './util.js';

export function DiskSpace() {
  const th = useTheme();
  useStore(mailStatus);
  const cfg = mailConfig.get();
  const names = accountNames(cfg.accounts);
  const [st, setSt] = useState(null);               // null while it is measured | { answer } | { error }
  const load = () => { setSt(null); mailRequest('disk-use', {}).then((answer) => setSt({ answer })).catch(() => setSt({ error: true })); };
  useEffect(load, []);
  const small = { fontSize: 12, color: th.textDim, textAlign: 'start', lineHeight: 1.45 };
  if (!st) return <Spinner size={14} />;
  if (st.error) return <Text style={small}>{t('mail.storage.failed')}</Text>;
  const { list, total } = diskRows(st.answer, cfg.accounts);
  const row = (key, label, bytes, n) => (
    <FormRow key={key} label={label}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 14 }}>
        {n === undefined ? null : <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'end' }}>{t('mail.storage.messages', { count: formatNumber(n), plural: n })}</Text>}
        <Text style={{ minWidth: 76, fontSize: 13, color: th.text, textAlign: 'end' }}>{formatBytes(bytes)}</Text>
      </View>
    </FormRow>
  );
  return (
    <>
      <Text style={small}>{t('mail.storage.hint')}</Text>
      {!list.length ? <Text style={small}>{t('mail.accounts.none')}</Text> : null}
      {list.length > 1 ? <GroupBox>{row('all', t('mail.allAccounts'), total)}</GroupBox> : null}
      {list.map((a) => (
        <GroupBox key={a.acct} title={`${names.get(a.acct) || a.acct} · ${formatBytes(a.bytes)}`}>
          {a.folders.map((f) => row(f.name, folderName(f), f.bytes, f.n))}
          {a.att ? row('att', t('mail.storage.att'), a.att) : null}
        </GroupBox>
      ))}
      <View style={{ flexDirection: 'row' }}><Button small label={t('mail.storage.again')} onClick={load} /></View>
    </>
  );
}
