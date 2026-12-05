// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_sound_scene (GitHub #332): Settings →
// Sound over pre.js's made-up sound server. A built-in card left on "pro-audio" has a row that says so and what it
// means; its pop-up lists the card's modes by a person's names (nothing connected left out); choosing one sends the
// card's own profile name and is remembered as the person's choice (settings.sound.modes); the graphics card's HDMI
// audio that is "off" with no display connected has no row, and neither has the Bluetooth headset. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textId = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const shownTexts = () => { const out = []; for (const [raw, s] of P.texts) { const id = P.parent.get(raw); if (id && box(id)) out.push(s); } return out; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const t = sdk.t;
  (async () => {
    await sleep(2500);
    P.sound.push();
    sdk.wm.open('settings', { args: { section: 'sound' } });
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'settings');
    if (w) { sdk.wm.resize(w.id, 980, 760); sdk.wm.center(w.id); }
    await sleep(1200);
    let all = shownTexts();
    step('the Sound cards section', all.includes(t('settings.sound.cards')));
    step('the built-in card has a row', all.includes('Built-in Audio'));
    step('it reads Pro Audio', all.includes(t('settings.sound.mode.pro')));
    step('and says what Pro Audio means', all.includes(t('settings.sound.mode.proHint')));
    step('the HDMI card that is off with no display connected has no row', !all.includes('Graphics card HDMI Audio') && !all.includes(t('settings.sound.mode.offHint')));
    step('the Bluetooth headset has no mode row', !all.includes('Test Headset'));
    await shot('sound-pro-audio');
    const pro = textId(t('settings.sound.mode.pro'));
    if (!pro) { log('done'); return; }
    click(pro);
    await sleep(900);
    all = shownTexts();
    const duplex = t('settings.sound.mode.withMic', { name: t('settings.sound.mode.analogStereo') });
    const hdmi2 = `${t('settings.sound.mode.hdmiStereo')} (2)`;
    step('the pop-up lists the modes by name', all.includes(duplex) && all.includes(hdmi2) && all.includes(t('settings.sound.mode.micOnly')) && all.includes(t('settings.sound.mode.off')),
      all.filter((s) => /stereo|surround|HDMI/i.test(s)).join(' | '));
    step('an output with nothing connected is not offered', !all.includes(t('settings.sound.mode.hdmiStereo')) && !all.some((s) => s === t('settings.sound.mode.notConnected', { name: t('settings.sound.mode.hdmiStereo') })));
    step('no raw profile name is shown', !all.some((s) => /^(output|input):|pro-audio/.test(s)));
    await shot('sound-modes-open');
    const row = textId(duplex);
    step('the analog row is there to click', !!row);
    if (row) click(row);
    await sleep(1200);
    const sent = P.sound.sent.filter((x) => x[0] === 'setProfile');
    step('the card\'s own profile name was sent', sent.length === 1 && sent[0][1] === 46 && sent[0][2] === 'output:analog-stereo+input:analog-stereo', JSON.stringify(sent));
    const mem = sdk.settings.get().sound || {};
    step('remembered as the person\'s choice', mem.modes && mem.modes['alsa_card.pci-0000_00_1f.3'] === 'output:analog-stereo+input:analog-stereo', JSON.stringify(mem));
    all = shownTexts();
    step('the row reads the new mode and the Pro Audio note is gone', all.includes(duplex) && !all.includes(t('settings.sound.mode.proHint')));
    step('the card\'s output and its port are listed', all.includes('Built-in Audio Analog Stereo') && all.includes('Speakers'));
    await shot('sound-analog');
    log('done');
  })();
})();
