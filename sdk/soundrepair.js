// soundrepair.js — the two repairs of sdk/soundcardmodel.js put to work (issue #332), with nothing of the session in
// it, so tests can drive it (server/tests/sound_repair_test.mjs); sdk/soundcards.js gives it lord.sound, the settings
// and the notices.
//
//   const r = createSoundRepair({ state, mem, saveMem, canAct, setProfile, setDefault, notify, tr, later, wait })
//   r.onState()                 a new sound state arrived
//   r.choseMode(card, profile)  the person chose a card's mode (Settings): remembered, then set
//   r.choseOutput(name)         the person chose an output (any list of outputs)
//
// A repair waits `wait` ms (3 s) after the first state that asks for it and is decided again from the state there is then:
// WirePlumber chooses a card's profile and the default output by itself a moment after a card or a display appears,
// and LordOS acts only on what stays wrong. It acts only where canAct() says so (the session on the monitor: never the
// login screen or an agent's desktop, which would decide with another memory). Each repair tells the person with a
// notice whose Undo puts things back and records that as the person's choice, so it is never repaired again.
import { cardRepairs, afterRepair, afterModeChoice, outputMove, modeLabel } from './soundcardmodel.js';

export function createSoundRepair({ state, mem, saveMem, canAct, setProfile, setDefault, notify, tr, later, wait = 3000 }) {
  let timer = null;
  const moved = [];                                   // outputs moved away from, this session
  const memNow = () => ({ ...(mem() || {}), moved });
  const cardByName = (name) => ((state() || {}).cards || []).find((c) => c && c.name === name) || null;
  const profileOf = (card, name) => ((card && card.profiles) || []).find((p) => p && p.name === name) || { name };

  function undoMode(r) {
    const card = cardByName(r.name);
    saveMem(afterModeChoice(mem(), r.name, r.from));  // the person wants it as it was: theirs from now on
    if (card) setProfile(card.index, r.from);
  }
  function undoOutput(m) {
    saveMem({ ...(mem() || {}), output: m.from });
    setDefault(m.from);
  }

  function run() {
    timer = null;
    if (!canAct()) return;
    const st = state();
    for (const r of cardRepairs(st, memNow())) {
      if (!setProfile(r.card, r.to)) continue;        // not sent: nothing changed, nothing to remember
      saveMem(afterRepair(mem(), r));
      const card = cardByName(r.name);
      notify({
        title: tr('settings.sound.fixed.title'),
        body: tr(r.from === 'off' ? 'settings.sound.fixed.off' : 'settings.sound.fixed.pro', { card: r.label, mode: modeLabel(profileOf(card, r.to), tr) }),
        undo: () => undoMode(r),
      });
    }
    const m = outputMove(st, memNow());
    if (m && setDefault(m.to)) {
      moved.push(m.from);
      notify({ title: tr('settings.sound.moved.title', { name: m.toLabel }), body: tr('settings.sound.moved.body', { name: m.fromLabel }), undo: () => undoOutput(m) });
    }
  }

  return {
    onState() {
      // one wait at a time, never restarted by the states that keep coming (a volume change, the level meter)
      if (timer !== null || !canAct()) return;
      const st = state();
      if (cardRepairs(st, memNow()).length || outputMove(st, memNow())) timer = later(run, wait);
    },
    choseMode(card, profile) {
      const c = ((state() || {}).cards || []).find((x) => x && x.index === card);
      if (!c || !c.name) return false;
      saveMem(afterModeChoice(mem(), c.name, profile));
      return setProfile(card, profile);
    },
    choseOutput(name) {
      if (name && (mem() || {}).output !== name) saveMem({ ...(mem() || {}), output: name });
    },
    pending: () => timer !== null,
  };
}
