// askless.jsx — what the person protected asks for less than it did, or isn't what this computer knew: said before anything is typed, once and with the same words for safes, Passwords and Backups
// (docs/SAFE-SETTINGS.md 9.1.1). No format can stop somebody who can write the file from putting there one that the password alone opens; this computer knows that it needed more, and says it.
//
//   lessTitle(kind, name)    the sheet's title. kind: 'both', it needed the password and the key; 'another', this isn't the one that was there; 'added', it has a way that was never seen here
//   <AskLess extra again />  both possibilities, and what to do in each. extra: a line of the caller's own, what else to do when it wasn't them; again: it changed after the person had said to go on
//   <LessWas extra />        once it is open, under lessText.ask(name): what each answer does. It goes by itself where it could only be known then
//   lessText: { anyway, ask(name), me, notMe }    the buttons and the second title. Only "it was me" makes this computer learn it
//
// Cancel is the sheet's first button and Enter's. Who refuses is the native ('asks-less'): this only says it.
// Two rules for who uses it. The person's yes is for the file they were told about and no other: it goes to the native with that file's mark. And "it wasn't me" says that it is closed only when it is:
// until then the sheet stays, with what uses it or what went wrong (sdk/safesheets.jsx WasItYou).
import { View, Text } from '@lordos/runtime';
import { spacing, typeScale } from './controls.jsx';
import { useTheme } from './theme.js';
import { t as tr } from './i18n.js';
import { lessOf } from './safemodel.js';

export const lessTitle = (kind, name) => tr(`safes.less.${lessOf(kind) || 'another'}`, { name });
export const lessText = {
  get anyway() { return tr('safes.open.anyway'); }, get me() { return tr('safes.less.me'); }, get notMe() { return tr('safes.less.notMe'); },
  ask: (name) => tr('safes.less.ask', { name }),
};

function Line({ mark, color, children }) {
  const t = useTheme();
  return (
    <View style={{ flexDirection: 'row', gap: spacing.m, paddingHorizontal: spacing.m, paddingVertical: 10, borderRadius: 8, backgroundColor: t.control }}>
      <Text style={{ width: 16, fontSize: 13, lineHeight: 1.4, fontWeight: 700, color, textAlign: 'center' }}>{mark}</Text>
      <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.body, lineHeight: 1.4, color: t.text, textAlign: 'start' }}>{children}</Text>
    </View>
  );
}
const WARN = '#ff9f0a';
export const AskLess = ({ extra, again }) => (
  <View accessibilityRole="alert" style={{ gap: spacing.s }}>
    {again ? <Line mark="!" color={WARN}>{tr('safes.less.again')}</Line> : null}
    <Line mark="✓" color="#30a14e">{tr('safes.less.you')}</Line>
    <Line mark="!" color={WARN}>{[tr('safes.less.not'), extra].filter(Boolean).join(' ')}</Line>
  </View>
);
export const LessWas = ({ extra }) => <Line mark="!" color={WARN}>{[tr('safes.less.askWhy'), extra].filter(Boolean).join(' ')}</Line>;
