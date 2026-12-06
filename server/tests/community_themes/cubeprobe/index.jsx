// A test fixture (installed --unchecked) for the desktop cube's gating (AGENTS.md "The desktop cube", docs/CUBE.md
// "Security tests"): a community theme never reaches lord.cube.*, neither from its own lord, nor through the SDK's
// facade, nor through LordOS's code it calls (switchDesktop with the cube effect chosen falls back to the slide).
// Its theme.json lists "cube" in supports: LordOS drops the name. Lines "CT …" go to the shell's log.
import { startShell, View, ThemeProvider, configureWindows, switchDesktop, activeDesktop, desktopList,
  cube, openCube, useCube, cubeAvailable, cubeEffect } from '@lordos/sdk';
import { apps } from '@lordos/apps';
import { useEffect } from 'react';

const out = (s) => console.log(`CT ${s}`);
const tryIt = (name, f) => { try { const r = f(); out(`${name} ALLOWED ${JSON.stringify(r)}`); } catch (e) { out(`${name} refused`); } };

configureWindows({ apps, workArea: (d) => ({ x: d.x, y: d.y, w: d.w, h: d.h }), chrome: { w: 0, h: 0 } });
// its own lord has no cube
out(`own lord.cube ${typeof lord.cube}`);
tryIt('lord.cube.available', () => lord.cube.available());
tryIt('lord.cube.open', () => lord.cube.open({ mode: 'rotate', faces: [{ id: 'd1' }, { id: 'd2' }], current: 0 }));
tryIt('lord.cube.snapshot', () => lord.cube.snapshot('d1'));
tryIt('lord.cube.config', () => lord.cube.config({ quality: 'high' }));
tryIt('globalThis.lord.cube.state', () => globalThis.lord.cube.state());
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
