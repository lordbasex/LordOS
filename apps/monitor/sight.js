// sight.js — (0.8.10) whether the Monitor's window is out of sight: minimized, on another desktop or wholly under an
// opaque window (sdk/windows.js useWindowsOutOfSight). Its live parts stop redrawing then (useMonitor's paused):
// a minimized Monitor on the CPU tab still drew its 21 charts every second, 50–75 ms each time on the main thread.
import { useAppWindow, useWindowsOutOfSight } from '@lordos/sdk';

export function useOutOfSight() {
  const id = useAppWindow()?.id || null;
  const hidden = useWindowsOutOfSight(id ? [id] : []);
  return !!id && hidden;
}
