// BrowserExt.jsx — Passwords → Browsers and sites: LordOS's own extension, installed in each browser of this computer or taken away
// (docs/PASSWORDS-BROWSER.md "Installing from Passwords"). lord-server does it (lord.vault.browserExt: one of three browsers, on or
// off) and says what there is; a browser only sees it the next time it starts. Nothing is put back by itself, ever.
import { View, Text, useTheme, Button, ConfirmDialog, LetterIcon, t } from '@lordos/sdk';
import { useState } from 'react';
import { extRows, extSet, toast } from './api.js';
import { Group, Hint } from './ui.jsx';

// what a row says. x: { id, name, state: 'off' | 'on' | 'other', all, path }; linked: a browser of that name is in the vault's list
function words(x, linked) {
  const browser = x.name;
  if (x.state === 'other') return t('passwords.web.ext.other', { path: x.path });
  if (x.state === 'off') return t('passwords.web.ext.off', { browser });
  return t(linked ? 'passwords.web.ext.linked' : 'passwords.web.ext.on', { browser });
}

// ask: the question before taking it away is the page's (BrowsersView), over all of it
export function BrowserExt({ linked, onRemoved, ask }) {
  const th = useTheme();
  const [rows, setRows] = useState(extRows);
  const [last, setLast] = useState('');            // the one just taken away, until the page is left
  const set = (x, on) => {
    const bad = extSet(x.id, on);
    if (bad) toast(t(bad === 'denied' ? 'passwords.web.ext.err.denied' : 'passwords.web.ext.err.io', { browser: x.name }));
    else { setLast(on ? '' : x.id); if (!on) onRemoved(x.name); }
    setRows(extRows());
  };
  if (!rows.length) return null;
  const keep = rows.filter((x) => x.keeps).map((x) => x.name);        // they don't take it back once it is removed in them: Chromium and Chrome
  const text = { fontSize: 12, color: th.textDim, textAlign: 'start', lineHeight: 17 };
  return (
    <View style={{ gap: 8 }}>
      <View style={{ gap: 2, marginTop: 6 }}>
        <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('passwords.web.ext.title')}</Text>
        <Hint>{t('passwords.web.ext.about')}</Hint>
      </View>
      <Group>
        {rows.map((x) => (
          <View key={x.id} style={{ flexDirection: 'row', alignItems: 'center', gap: 12, paddingVertical: 12 }}>
            <LetterIcon size={36} name={x.name} />
            <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
              <Text style={{ fontSize: 14, fontWeight: 600, color: th.text, textAlign: 'start' }}>{x.name}</Text>
              <Text style={text}>{last === x.id && x.state === 'off' ? t('passwords.web.ext.gone', { browser: x.name }) : words(x, linked.includes(x.name))}</Text>
              {x.all && x.state !== 'other' ? <Text style={text}>{t('passwords.web.ext.all')}</Text> : null}
            </View>
            {x.state === 'on' ? <Button small label={t('passwords.web.take')} onClick={() => ask({ x, yes: () => set(x, false) })} />
              : x.state === 'off' ? <Button small primary final label={t('passwords.web.ext.install')} onClick={() => set(x, true)} /> : null}
          </View>
        ))}
      </Group>
      {keep.length ? <Hint>{keep.length > 1 ? t('passwords.web.ext.keeps2', { one: keep[0], two: keep[1] }) : t('passwords.web.ext.keeps', { browser: keep[0] })}</Hint> : null}
    </View>
  );
}

export function RemoveExt({ x, onYes, onNo }) {
  return (
    <ConfirmDialog destructive title={t('passwords.web.ext.removeAsk', { browser: x.name })} okLabel={t('passwords.web.take')} cancelLabel={t('passwords.cancel')} onOk={onYes} onCancel={onNo}
      detail={[t('passwords.web.ext.removeBody', { browser: x.name }), x.all ? t('passwords.web.ext.removeAll') : ''].filter(Boolean).join(' ')} />
  );
}
