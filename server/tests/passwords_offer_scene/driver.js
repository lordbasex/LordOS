// driver.js — goes after the theme bundle in tests/app_scene_headless.sh passwords_offer_scene (docs/PASSWORDS-VAULTS.md V7): two .kdbx opened
// one after the other while Passwords isn't running, as a double click does. The real lord.vault.offer, the real isolated Passwords, through
// the broker. Its home can't be in memory (a vault isn't taken there): TMPDIR on a disk. What Passwords asks is in the pictures.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const log = (s) => lord.log(`APP-SCENE ${s}`), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const own = () => sdk.windows.get().filter((w) => w.args?.pkg && w.args?.appId === 'passwords');
  const shot = async (n, name) => {
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    step(`shot ${n} ${name}`, !!(r && r.ok !== false));
  };
  (async () => {
    await sleep(2500);
    sdk.getApp('passwords').protected = false;
    const given = [], real = lord.broker.openArgs;
    lord.broker.openArgs = (id, json, more) => { const r = real(id, json, more); given.push([id, json, r]); return r; };
    const H = `${lord.fs.home()}/Keys`;
    for (const f of ['Work', 'Family']) { sdk.openFileWithApps(`${H}/${f}.kdbx`, `${f}.kdbx`); await sleep(300); }
    for (let i = 0; i < 60 && !own().length; i++) await sleep(500);
    step('one Passwords, in its own process', own().length === 1, `${own().length}`);
    await sleep(6000);
    step('both reached the broker, and no path', given.length > 0 && given.every((g) => g[0] === 'passwords' && !g[1].includes(lord.fs.home())) && ['Work.kdbx', 'Family.kdbx'].every((n) => given[given.length - 1][1].includes(n)), given.map((g) => g[1].length).join());
    await shot(1, 'the question, in the real Passwords');
    sdk.openFileWithApps(`${H}/Damaged.kdbx`, 'Damaged.kdbx');
    await sleep(2500);
    step('still one', own().length === 1);
    await shot(2, 'another one opened with it running');
  })().catch((e) => log(`error missing (${e && e.message})`)).then(() => log('done'));
})();
