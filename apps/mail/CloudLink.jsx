// CloudLink.jsx — Mail stage 7: a large attachment sent as a link through LordOS Cloud (docs/MAIL.md "Beyond the classic
// client"). The person picks one of their cloud accounts, a folder and how long the link lasts; lord-server copies the file
// there and makes its public link (server/src/mail/mailxjobs.h). The sheet and its button are the person's own (handsDeny):
// an AI agent never shares a file.
import { useState } from 'react';
import { View, Text, useTheme, Button, TextInput, Dropdown, t, mailCloudAccounts, mailCloudLink, formatDate } from '@lordos/sdk';
import { Sheet } from './Setup.jsx';

export const LARGE_ATTACHMENT = 25 * 1024 * 1024;   // over this, Compose offers "Send as a Link"
const EXPIRES = ['1d', '7d', '30d', 'never'];

// file: a path (Mail in the session) or { fd, name, size } (Mail in its own process). onDone(line): the text to put in
// the message, with the link.
export function CloudLinkSheet({ file, name, onDone, onCancel }) {
  const th = useTheme();
  const [accounts] = useState(() => mailCloudAccounts());
  const [account, setAccount] = useState(accounts[0]?.name || '');
  const [folder, setFolder] = useState(t('mail.cloud.defaultFolder'));
  const [expire, setExpire] = useState('7d');
  const [st, setSt] = useState({ phase: 'idle', error: '' });
  const go = async () => {
    setSt({ phase: 'uploading', error: '' });
    try {
      const r = await mailCloudLink({ account, folder: folder.trim().replace(/^\/+|\/+$/g, ''), name, expire }, file);
      const until = r.expires ? ` ${t('mail.cloud.until', { date: formatDate(new Date(r.expires)) })}` : '';
      onDone(`${name}: ${r.url}${until}`);
    } catch (e) {
      setSt({ phase: 'idle', error: t('mail.cloud.failed', { code: e.code || 'failed' }) });
    }
  };
  return (
    <Sheet width={480} handsDeny>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.cloud.title', { name })}</Text>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.cloud.body')}</Text>
      {accounts.length ? (
        <>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
            <Text style={{ width: 110, fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.cloud.account')}</Text>
            <Dropdown small width={260} value={account} onChange={setAccount} options={accounts.map((a) => [a.name, a.name])} />
          </View>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
            <Text style={{ width: 110, fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.cloud.folder')}</Text>
            <TextInput value={folder} onChange={setFolder} style={{ width: 260 }} />
          </View>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
            <Text style={{ width: 110, fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.cloud.expire')}</Text>
            <Dropdown small width={260} value={expire} onChange={setExpire} options={EXPIRES.map((e) => [e, t(`mail.cloud.exp.${e}`)])} />
          </View>
        </>
      ) : <Text style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{t('mail.cloud.none')}</Text>}
      {st.error ? <Text style={{ fontSize: 12, color: '#d64545', textAlign: 'start' }}>{st.error}</Text> : null}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.cancel')} onClick={onCancel} disabled={st.phase === 'uploading'} />
        {accounts.length ? (
          <Button primary final handsDeny busy={st.phase === 'uploading'} disabled={!account || st.phase === 'uploading'}
            label={st.phase === 'uploading' ? t('mail.cloud.uploading') : t('mail.cloud.send')} onClick={go} />
        ) : null}
      </View>
    </Sheet>
  );
}
