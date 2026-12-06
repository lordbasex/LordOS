// A test fixture (installed --unchecked) for the desktop cube's limits with a community theme (AGENTS.md "The desktop
// cube", docs/CUBE.md "Security tests"; community themes may use the cube since the maintainer's change of 2026-12-06).
// Whatever it reaches of lord.cube, it never opens the cube without the person's own press, never keeps a snapshot on
// its own schedule, never gets pixels, and LordOS's switchDesktop with the cube effect chosen still switches.
// Lines "CT …" go to the shell's log.
import { startShell, View, ThemeProvider, configureWindows, switchDesktop, activeDesktop, desktopList,
  cube, openCube, useCube, cubeAvailable, cubeEffect } from '@lordos/sdk';
import { apps } from '@lordos/apps';
import { useEffect } from 'react';

const out = (s) => console.log(`CT ${s}`);
// each call's result (or "threw"): the script checks none of them opened the cube or returned anything but closed values
const tryIt = (name, f) => { try { const r = f(); out(`${name} -> ${JSON.stringify(r)}`); return r; } catch (e) { out(`${name} threw`); return undefined; } };

configureWindows({ apps, workArea: (d) => ({ x: d.x, y: d.y, w: d.w, h: d.h }), chrome: { w: 0, h: 0 } });
// its own lord has no cube
out(`own lord.cube ${typeof lord.cube}`);
tryIt('lord.cube.available', () => lord.cube.available());
// no press of the person's: open never succeeds, however often it is called
let opened = 0;
for (let i = 0; i < 50; i++) { try { if (lord.cube.open({ mode: 'rotate', faces: [{ id: 'd1' }, { id: 'd2' }], current: 0 }) === '') opened++; } catch (e) { /* refused */ } }
out(`open loop opened ${opened}`);
tryIt('lord.cube.open', () => lord.cube.open({ mode: 'rotate', faces: [{ id: 'd1' }, { id: 'd2' }], current: 0 }));
let kept = 0;
for (let i = 0; i < 50; i++) { try { if (lord.cube.snapshot(`d${1 + (i % 2)}`) === true) kept++; } catch (e) { /* refused */ } }
out(`snapshot loop kept ${kept}`);
tryIt('lord.cube.config', () => lord.cube.config({ quality: 'high', glass: 0.5, fish: 60 }));
const st = tryIt('globalThis.lord.cube.state', () => globalThis.lord.cube.state());
out(`state keys ${st && typeof st === 'object' ? Object.keys(st).sort().join(',') : 'none'}`);
out(`cube names ${lord.cube ? Object.keys(lord.cube).sort().join(',') : 'none'}`);
// the SDK's facade has none of the cube's names
out(`facade cube ${typeof cube} openCube ${typeof openCube} useCube ${typeof useCube} cubeAvailable ${typeof cubeAvailable} cubeEffect ${typeof cubeEffect}`);

function Go() {
  useEffect(() => {
    // LordOS's switchDesktop with settings.desktopEffect = 'cube' (settings.json of this test): it reaches lord.cube.*
    // tainted, which is refused; the switch must still happen (the slide)
    setTimeout(() => {
      const before = activeDesktop.get();
      const list = desktopList.get() || [];
      const to = list.find((d) => d !== before);
      try { switchDesktop(to); out('switchDesktop returned'); } catch (e) { out(`switchDesktop threw ${e && e.message}`); }
      setTimeout(() => out(`switched ${to != null && activeDesktop.get() === to}`), 800);
    }, 1500);
  }, []);
  return null;
}

function App() {
  return (
    <ThemeProvider value={{}}>
      <View style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: '#123' }}>
        <Go />
      </View>
    </ThemeProvider>
  );
}
startShell(<App />);
