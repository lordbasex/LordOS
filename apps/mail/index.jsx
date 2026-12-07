// Mail — a native mail app in the layout of a classic desktop client (Mail roadmap stage 1, docs/MAIL.md "The window"):
// the folder pane with its rail, the message list (Focused / Other, date sections, conversations), the reading pane and
// My Day (Main.jsx); compose windows (Compose.jsx) and the Settings window (Settings.jsx). Everything comes from the
// sandboxed helper lord-maild (docs/MAIL.md): IMAP with IDLE, SMTP, a local cache with an offline search index, and
// HTML turned into our own views without running anything.
import { View, useAppWindow, registerDockActions, trackMailStatus, AppAppearance } from '@lordos/sdk';
import { Compose } from './Compose.jsx';
import { MailMain } from './Main.jsx';
import { MailSettings } from './Settings.jsx';
import { useMailPrefs } from './prefs.js';
import { startHandsEvents } from './handsevents.js';

// ---- icon: an envelope on a blue tile (our own drawing) ----

export function Icon({ size: s }) {
  return (
    <View style={{ width: s, height: s, borderRadius: s * 0.225, background: 'linear-gradient(165deg, #3fa9ff, #0a5fd0)', overflow: 'hidden',
      boxShadow: `0 ${s * 0.04}px ${s * 0.12}px rgba(0,0,0,0.35)` }}>
      <View style={{ position: 'absolute', left: s * 0.16, top: s * 0.27, width: s * 0.68, height: s * 0.46, borderRadius: s * 0.06, backgroundColor: '#ffffff',
        boxShadow: `0 ${s * 0.02}px ${s * 0.05}px rgba(0,0,0,0.25)` }} />
      {/* the flap: two stacked bands narrowing to a point */}
      {[0, 1, 2, 3, 4].map((i) => (
        <View key={i} style={{ position: 'absolute', left: s * (0.2 + i * 0.06), top: s * (0.31 + i * 0.045), width: s * (0.6 - i * 0.12), height: Math.max(1, s * 0.04),
          borderRadius: s * 0.02, backgroundColor: i === 4 ? '#0a5fd0' : '#cfe6ff' }} />
      ))}
    </View>
  );
}

// ---- the window ----

export default function Mail() {
  const { args } = useAppWindow();
  trackMailStatus();                      // only in its own process (lord.mail.appMode)
  // Settings → General → Appearance: Mail light or dark whatever the system's mode, in every window of it
  const { appearance } = useMailPrefs();
  return (
    <AppAppearance appearance={appearance}>
      {args?.compose ? <Compose draft={typeof args.compose === 'object' ? args.compose : {}} />
        : args?.settings ? <MailSettings initial={typeof args.settings === 'string' ? args.settings : 'general'} />
          : <MailMain />}
    </AppAppearance>
  );
}

// what happened in Mail, for an AI agent that uses it through Hands (handsevents.js): no content, dropped while Hands is off
startHandsEvents();

// The Dock's quick action: New Message (a compose window; sdk/dock.js).
registerDockActions('mail', () => [{ id: 'compose', label: 'mail.compose.newMessage', args: { compose: true }, new: true }]);
