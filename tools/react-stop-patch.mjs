// react-stop-patch.mjs — what React's scheduler and react-reconciler get in every bundle LordOS builds with them
// (tools/build-theme.mjs), so the shell can go on after the watchdog stopped a JavaScript task (server/src/wdog.h,
// server/src/ui/js.c after_stop, runtime/index.js __lordStopped).
//
// The watchdog stops a task with QuickJS's uncatchable "interrupted" error: no catch and no finally of the stopped code
// runs. React keeps its state in module variables that only its own finally blocks put back: the scheduler's "a task is
// running" (isMessageLoopRunning, isPerformingWork) stayed true and it never ran another task, and React's
// executionContext kept "rendering" or "committing". The shell answered input but drew nothing new until the session
// restarted (2026-12-06, a memory stall of the VM: the clock stood still). Each package gets one function that does what
// those finally blocks would have done:
//   scheduler:        unstable_lordReset()  nothing running, the queue's next task (or timer) asked for again
//   react-reconciler: lordAbort(roots)       a render cut halfway unwound as React unwinds one that threw, a cut commit
//                                            forgotten, the scheduler reset and the roots scheduled again; it returns
//                                            where the task was stopped: 'render', 'commit' (the screen may be
//                                            half-changed: the caller mounts the tree again) or 'idle'
// Both read only names of the exact versions in package-lock.json: if a React update renames one, the build fails here
// (never a bundle without the functions). Pure: tests/react_stop_patch_test.mjs.
import fs from 'node:fs';
import path from 'node:path';

const SCHEDULER_NAMES = ['isMessageLoopRunning', 'isPerformingWork', 'isHostCallbackScheduled', 'isHostTimeoutScheduled',
  'needsPaint', 'taskTimeoutID', 'localClearTimeout', 'currentTask', 'currentPriorityLevel', 'taskQueue', 'timerQueue',
  'peek', 'schedulePerformWorkUntilDeadline', 'requestHostTimeout', 'handleTimeout'];

const RECONCILER_NAMES = ['executionContext', 'workInProgress', 'workInProgressRoot', 'workInProgressRootRenderLanes',
  'workInProgressSuspendedReason', 'workInProgressThrownValue', 'workInProgressTransitions', 'workInProgressRootExitStatus',
  'resetWorkInProgressStack', 'index$jscomp$0', 'valueStack', 'lastContextDependency', 'currentlyRenderingFiber$1',
  'ReactSharedInternals', 'ContextOnlyDispatcher', 'isFlushingWork', 'didScheduleMicrotask', 'pendingEffectsStatus',
  'pendingEffectsRoot', 'pendingFinishedWork', 'pendingEffectsLanes', 'pendingEffectsRemainingLanes',
  'pendingPassiveTransitions', 'pendingRecoverableErrors', 'pendingViewTransition', 'nestedUpdateCount',
  'rootWithNestedUpdates', 'cancelCallback$1', 'ensureRootIsScheduled', 'Scheduler', 'noTimeout', 'cancelTimeout'];

const has = (src, name) => new RegExp(`(^|[^A-Za-z0-9_$])${name.replace(/\$/g, '\\$')}([^A-Za-z0-9_$]|$)`).test(src);

function check(src, names, what) {
  const missing = names.filter((n) => !has(src, n));
  if (missing.length) throw new Error(`${what}: ${missing.join(', ')} not found; React changed: review tools/react-stop-patch.mjs`);
}

export function patchScheduler(src) {
  check(src, SCHEDULER_NAMES, 'scheduler');
  return `${src}
// LordOS (tools/react-stop-patch.mjs): what performWorkUntilDeadline's finally blocks would have done for a stopped task
exports.unstable_lordReset = function () {
  var was = isMessageLoopRunning || isPerformingWork;
  -1 !== taskTimeoutID && localClearTimeout(taskTimeoutID);
  taskTimeoutID = -1;
  isPerformingWork = isHostCallbackScheduled = isHostTimeoutScheduled = isMessageLoopRunning = needsPaint = !1;
  currentTask = null;
  currentPriorityLevel = 3;
  if (null !== peek(taskQueue))
    (isHostCallbackScheduled = !0), (isMessageLoopRunning = !0), schedulePerformWorkUntilDeadline();
  else {
    var first = peek(timerQueue);
    null !== first && ((isHostTimeoutScheduled = !0), requestHostTimeout(handleTimeout, first.startTime - exports.unstable_now()));
  }
  return was;
};
`;
}

const RECONCILER_END = '  return exports;\n};\nmodule.exports.default = module.exports;';

export function patchReconciler(src) {
  check(src, RECONCILER_NAMES, 'react-reconciler');
  const at = src.lastIndexOf(RECONCILER_END);
  if (at < 0 || src.indexOf(RECONCILER_END) !== at) throw new Error('react-reconciler: the end of its factory was not found; review tools/react-stop-patch.mjs');
  const add = `  // LordOS (tools/react-stop-patch.mjs): what the stopped task's catch and finally blocks would have done
  exports.lordAbort = function (roots) {
    var phase = 0 !== (executionContext & 4) ? "commit" : 0 !== (executionContext & 2) ? "render" : "idle";
    if (null !== workInProgress) {
      // cut inside a unit of work: unwound with that fiber, as React does for one that threw (handleThrow); a render
      // that only yielded has done none of its next fiber yet
      "render" === phase && 0 === workInProgressSuspendedReason && (workInProgressSuspendedReason = 1);
      try { resetWorkInProgressStack(); } catch (e) {}
    }
    for (; -1 < index$jscomp$0; ) (valueStack[index$jscomp$0] = null), index$jscomp$0--;
    workInProgress = workInProgressRoot = null;
    workInProgressRootRenderLanes = workInProgressSuspendedReason = workInProgressRootExitStatus = 0;
    workInProgressThrownValue = workInProgressTransitions = null;
    lastContextDependency = currentlyRenderingFiber$1 = null;
    ReactSharedInternals.H = ContextOnlyDispatcher;
    ReactSharedInternals.T = null;
    executionContext = 0;
    isFlushingWork = !1;
    if ("commit" === phase)
      (pendingEffectsStatus = pendingEffectsLanes = pendingEffectsRemainingLanes = 0),
        (pendingEffectsRoot = pendingFinishedWork = pendingPassiveTransitions = pendingRecoverableErrors = pendingViewTransition = null);
    nestedUpdateCount = 0;
    rootWithNestedUpdates = null;
    var i, root;
    // and a finished tree waiting for its commit (a throttled one): rendered again instead, its unplaced nodes are gone
    for (i = 0; roots && i < roots.length; i++)
      (root = roots[i]),
        null !== root.callbackNode && cancelCallback$1(root.callbackNode),
        (root.callbackNode = null),
        (root.callbackPriority = 0),
        root.timeoutHandle !== noTimeout && (cancelTimeout(root.timeoutHandle), (root.timeoutHandle = noTimeout)),
        null !== root.cancelPendingCommit && ((root = root.cancelPendingCommit), (roots[i].cancelPendingCommit = null), root());
    "function" === typeof Scheduler.unstable_lordReset && Scheduler.unstable_lordReset();
    didScheduleMicrotask = !1;
    for (i = 0; roots && i < roots.length; i++) ensureRootIsScheduled(roots[i]);
    return phase;
  };
`;
  return src.slice(0, at) + add + src.slice(at);
}

// The esbuild plugin: every bundle with React gets both (production builds only read the .production.js files)
export const reactStopPlugin = {
  name: 'lordos-react-stop',
  setup(b) {
    b.onLoad({ filter: /[\\/]node_modules[\\/]scheduler[\\/]cjs[\\/]scheduler\.production\.js$/ }, (a) =>
      ({ contents: patchScheduler(fs.readFileSync(a.path, 'utf8')), loader: 'js', resolveDir: path.dirname(a.path) }));
    b.onLoad({ filter: /[\\/]node_modules[\\/]react-reconciler[\\/]cjs[\\/]react-reconciler\.production\.js$/ }, (a) =>
      ({ contents: patchReconciler(fs.readFileSync(a.path, 'utf8')), loader: 'js', resolveDir: path.dirname(a.path) }));
  },
};
