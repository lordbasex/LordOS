// PICTURES ONLY: invented apps in hard-coded Spanish. prepare.sh puts it in place of apps/settings/Privacy.jsx in a
// throwaway copy of the tree; no file of the app imports it, so Settings keeps the real Privacy page.
import { View, Text, Segmented, Toggle, useTheme, useStore, spacing, typeScale } from '@lordos/sdk';
import { useState } from 'react';
import { Stack, Section, SettingRow, Note, StatusDot, PopUp } from './ui.jsx';
import { mock } from './menu.jsx';

const COLORS = { Charla: '#5e5ce6', 'Radio de barrio': '#ff9f0a', 'Taller de video': '#30b0c7', Pizarra: '#34c759', 'Clases en vivo': '#bf5af2', Mapas: '#30d158' };
function AppIcon({ name }) {
  return <View style={{ width: 22, height: 22, borderRadius: 5, alignItems: 'center', justifyContent: 'center', backgroundColor: COLORS[name] || '#8e8e93' }}><Text style={{ fontSize: 12, fontWeight: 700, color: '#fff' }}>{name[0]}</Text></View>;
}
function Ask({ name, kind, value, two }) {
  const [v, set] = useState(value);
  return (
    <SettingRow icon={<AppIcon name={name} />} label={name} hint={kind}>
      <Segmented small final value={v} onChange={set} options={[['allow', 'Permitir'], ...(two ? [] : [['ask', 'Preguntar']]), ['deny', 'Denegar']]} />
    </SettingRow>
  );
}
function Block({ name, kind, on, word }) {
  const t = useTheme();
  const [v, set] = useState(!!on);
  return (
    <SettingRow icon={<AppIcon name={name} />} label={name} hint={kind}>
      <Text style={{ fontSize: typeScale.callout, color: t.textDim }}>Bloquear</Text>
      <Toggle small on={v} onChange={set} />
    </SettingRow>
  );
}
function Share({ name, kind, value, two }) {
  const [v, set] = useState(value);
  const all = [['ask', 'Preguntar qué mostrar'], ['full', 'Permitir pantalla completa sin preguntar'], ['deny', 'No permitir']];
  return <SettingRow icon={<AppIcon name={name} />} label={name} hint={kind}><PopUp width={300} final value={v} onChange={set} options={two ? [all[0], all[2]] : all} /></SettingRow>;
}
const PAGES = {
  screen3: () => (<>
    <Section title="Programas de Linux y Flatpak" footer="La pantalla incluye las ventanas. Mientras un programa comparte, ves el indicador verde en la barra y podés pararlo ahí.">
      <Share name="Charla" kind="App Flatpak" value="ask" />
      <Share name="Clases en casa" kind="Programa de Linux" value="full" />
      <Share name="Pizarra" kind="Programa de Linux" value="deny" />
      <Share name="Taller de video" kind="En tu carpeta personal" value="ask" two />
    </Section>
    <Section title="Apps de LordOS y apps web">
      <Ask name="Capturas" kind="App de LordOS" value="allow" two />
      <Ask name="Clases en vivo" kind="App web" value="ask" />
    </Section>
  </>),
  camera: () => (<>
    <Section title="Te preguntan antes">
      <Ask name="Cámara" kind="App de LordOS" value="ask" />
      <Ask name="LordOS Studio" kind="App de LordOS" value="allow" />
      <Ask name="Clases en vivo" kind="App web" value="ask" />
    </Section>
    <Section title="Programas de Linux y Flatpak" footer="Estos programas no te preguntan antes. Si bloqueás uno, reinicialo: el que ya está abierto puede seguir usando la cámara.">
      <Block name="Charla" kind="App Flatpak"  />
      <Block name="Pizarra" kind="Programa de Linux"  on />
      <Block name="Taller de video" kind="Programa de Linux"  />
    </Section>
  </>),
  mic: () => (<>
    <Section title="En uso ahora"><SettingRow icon={<StatusDot color="#ff9f0a" />} label="Grabadora de voz" /></Section>
    <Section title="Te preguntan antes">
      <Ask name="Grabadora de voz" kind="App de LordOS" value="allow" />
      <Ask name="LordOS Studio" kind="App de LordOS" value="ask" />
      <Ask name="Clases en vivo" kind="App web" value="ask" />
    </Section>
    <Section title="Programas de Linux y Flatpak" footer="Estos programas no te preguntan antes. Si bloqueás uno, reinicialo: el que ya está abierto puede seguir usando el micrófono.">
      <Block name="Charla" kind="App Flatpak"  />
      <Block name="Radio de barrio" kind="Programa de Linux"  />
    </Section>
  </>),
  screen: () => (<>
    <Section title="Te preguntan antes">
      <Ask name="Capturas" kind="App de LordOS" value="allow" two />
      <Ask name="Clases en vivo" kind="App web" value="ask" />
    </Section>
    <Section title="Programas de Linux y Flatpak" footer="Cada vez que uno quiere ver la pantalla, LordOS te pregunta qué pantalla o qué ventana. Si lo bloqueás, no puede verla y no te pregunta.">
      <Block name="Charla" kind="App Flatpak"  />
      <Block name="Pizarra" kind="Programa de Linux"  on />
    </Section>
    <Section title="Compartir pantalla y sonido" footer="Apps que pueden mostrar tu pantalla y tu sonido a las personas con las que te conectan. Si elegís Denegar, lo que se esté compartiendo termina.">
      <Ask name="Soporte a distancia" kind="App Flatpak" value="ask" />
    </Section>
  </>),
};
export function PrivacySettings() {
  const page = useStore(mock, (m) => (m.page.privacy === 'screen' && m.three ? 'screen3' : m.page.privacy));
  const P = PAGES[page] || PAGES.camera;
  return <Stack><P /></Stack>;
}
