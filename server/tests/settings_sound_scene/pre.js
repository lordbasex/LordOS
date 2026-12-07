// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_sound_scene (a test tool, never shipped):
// a made-up sound server in place of lord.sound (nothing of the real one is read or changed: the scene's runtime
// folder has no PipeWire), shaped like the report of issue #332: a built-in card left on "pro-audio", a graphics
// card's HDMI audio "off" with no display that plays, a Bluetooth headset. It also keeps which text each node shows
// and where it hangs, so driver.js can find and click them.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });

  const P = (name, description, sinks, sources, priority, available = true) => ({ name, description, sinks, sources, priority, available });
  const port = (name, description, available) => ({ name, description, priority: 100, available });
  const dev = (index, name, description, card, def, ports, extra) => ({ index, name, description, icon: '', formFactor: '', bus: 'pci', volume: [0.512, 0.512], level: 0.512,
    mute: false, state: 1, card, default: def, ports, activePort: ports[0] ? ports[0].name : '', ...extra });
  const DUPLEX = 'output:analog-stereo+input:analog-stereo';
  const state = {
    connected: true, server: 'PulseAudio (on PipeWire 1.4.2)', version: '15.0.0', defaultSink: 'alsa_output.pci-0000_00_1f.3.pro-output-0', defaultSource: '', meter: -1, spectrum: null,
    sinks: [dev(60, 'alsa_output.pci-0000_00_1f.3.pro-output-0', 'Built-in Audio Pro', 46, true, [], { monitor: 70 })],
    sources: [dev(71, 'alsa_input.pci-0000_00_1f.3.pro-input-0', 'Built-in Audio Pro', 46, true, [], { monitorOf: -1 })],
    inputs: [], outputs: [],
    cards: [
      { index: 46, name: 'alsa_card.pci-0000_00_1f.3', description: 'Built-in Audio', api: 'alsa', bus: 'pci', activeProfile: 'pro-audio', profiles: [
        P('off', 'Off', 0, 0, 0), P(DUPLEX, 'Analog Stereo Duplex', 1, 1, 6565), P('output:analog-stereo', 'Analog Stereo Output', 1, 0, 6500),
        P('input:analog-stereo', 'Analog Stereo Input', 0, 1, 65), P('output:hdmi-stereo', 'Digital Stereo (HDMI) Output', 1, 0, 5900, false),
        P('output:hdmi-stereo-extra1', 'Digital Stereo (HDMI 2) Output', 1, 0, 5700), P('output:hdmi-stereo-extra1+input:analog-stereo', 'Digital Stereo (HDMI 2) Output + Analog Stereo Input', 1, 1, 5765),
        P('output:hdmi-surround-extra1', 'Digital Surround 5.1 (HDMI 2) Output', 1, 0, 800), P('output:hdmi-surround71-extra1', 'Digital Surround 7.1 (HDMI 2) Output', 1, 0, 600),
        P('pro-audio', 'Pro Audio', 4, 1, 1)] },
      { index: 47, name: 'alsa_card.pci-0000_01_00.1', description: 'Graphics card HDMI Audio', api: 'alsa', bus: 'pci', activeProfile: 'off', profiles: [
        P('off', 'Off', 0, 0, 0), P('output:hdmi-stereo', 'Digital Stereo (HDMI) Output', 1, 0, 5900, false), P('pro-audio', 'Pro Audio', 1, 0, 1)] },
      { index: 57, name: 'bluez_card.00_AA_01_01_00_01', description: 'Test Headset', api: 'bluez5', bus: 'bluetooth', activeProfile: 'a2dp-sink', profiles: [
        P('off', 'Off', 0, 0, 0), P('a2dp-sink', 'High Fidelity Playback (A2DP Sink)', 1, 0, 19), P('headset-head-unit', 'Headset Head Unit (HSP/HFP)', 1, 1, 2)] },
    ],
  };
  const sent = [];
  const push = () => { if (typeof globalThis.__lordSound === 'function') globalThis.__lordSound('state', JSON.parse(JSON.stringify(state))); };
  const stub = { state: () => JSON.parse(JSON.stringify(state)) };
  for (const k of ['setVolume', 'setMute', 'setDefault', 'setPort', 'move', 'meter', 'play', 'spectrum', 'scheme']) stub[k] = (...a) => { sent.push([k, ...a]); return true; };
  // like snd_set_profile: a card of the state and one of that card's own profiles; the card then lists the outputs of
  // its new profile
  stub.setProfile = (card, profile) => {
    const c = state.cards.find((x) => x.index === card);
    sent.push(['setProfile', card, profile]);
    if (!c || !c.profiles.some((p) => p.name === profile)) return false;
    c.activeProfile = profile;
    if (card === 46) {
      const analog = /analog-stereo/.test(profile.split('+')[0]);
      state.sinks = profile === 'off' ? [] : [profile === 'pro-audio' ? dev(60, 'alsa_output.pci-0000_00_1f.3.pro-output-0', 'Built-in Audio Pro', 46, true, [], { monitor: 70 })
        : analog ? dev(61, 'alsa_output.pci-0000_00_1f.3.analog-stereo', 'Built-in Audio Analog Stereo', 46, true, [port('analog-output-speaker', 'Speakers', null), port('analog-output-headphones', 'Headphones', false)], { monitor: 72 })
          : dev(62, 'alsa_output.pci-0000_00_1f.3.hdmi-stereo-extra1', 'Built-in Audio Digital Stereo (HDMI 2)', 46, true, [port('hdmi-output-1', 'HDMI / DisplayPort 2', true)], { monitor: 73 })];
      state.sources = /input:/.test(profile) ? [dev(74, 'alsa_input.pci-0000_00_1f.3.analog-stereo', 'Built-in Audio Analog Stereo', 46, true, [port('analog-input-internal-mic', 'Internal Microphone', null)], { monitorOf: -1 })] : [];
      state.defaultSink = state.sinks[0] ? state.sinks[0].name : '';
    }
    setTimeout(push, 50);
    return true;
  };
  lord.sound = stub;
  globalThis.__appScene = { texts, parent, sound: { state, sent, push } };
})();
