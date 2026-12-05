// soundcards.js — a built-in or USB sound card's output mode in the session (issue #332): what Settings → Sound sets,
// what LordOS remembers of the person's choices, and the two repairs (sdk/soundrepair.js, sdk/soundcardmodel.js):
// a card found on "pro-audio" or "off" gets its best profile once, and a default output with nothing connected gives
// way to one that has. startShell calls startSoundCards().
//
// settings.sound = { modes: { [card name]: profile } the modes the person chose, fixed: { [card name]: the profile it
// was found on } cards repaired once, output: the output the person chose last }. A new, optional key: no migration.
import { settings } from './settings.js';
import { notify } from './notify.js';
import { t } from './i18n.js';
import { wm } from './windows.js';
import { sound, soundState, setSoundChoiceHook } from './sound.js';
import { createSoundRepair } from './soundrepair.js';

const mem = () => { const m = settings.get().sound; return m && typeof m === 'object' ? m : {}; };
const saveMem = (m) => settings.set((s) => ({ ...s, sound: { modes: m.modes || {}, fixed: m.fixed || {}, output: m.output || '' } }));
// the session lord-sessiond shows on the monitor: not the login screen, not a session with no display (an agent's)
const onMonitor = () => { try { return typeof lord.greeter === 'undefined' && lord.session?.onMonitor?.() === true; } catch (e) { return false; } };

let auto = false;                                     // a default output LordOS sets itself is not the person's choice
const repair = createSoundRepair({
  state: () => soundState.get(), mem, saveMem, canAct: onMonitor,
  setProfile: (card, profile) => sound.setProfile(card, profile),
  setDefault: (name) => { auto = true; try { return sound.setDefault('sink', name); } finally { auto = false; } },
  notify: ({ title, body, undo }) => notify({
    app: 'settings', title, body, timeout: 15000,
    actions: [{ id: 'undo', label: t('settings.sound.fixed.undo'), run: undo }],
    defaultAction: { id: 'open', run: () => wm.open('settings', { args: { section: 'sound' } }) },
  }),
  tr: t, later: (fn, ms) => setTimeout(fn, ms),
});

// Settings → Sound: the person chooses a card's mode. Remembered, so LordOS never changes that card by itself.
export const setCardMode = (card, profile) => repair.choseMode(card, profile);

let started = false;
export function startSoundCards() {
  if (started || !sound.available() || typeof lord.greeter !== 'undefined') return;
  started = true;
  setSoundChoiceHook((kind, name) => { if (kind === 'sink' && !auto) repair.choseOutput(name); });
  soundState.subscribe(() => repair.onState());
  repair.onState();
}
