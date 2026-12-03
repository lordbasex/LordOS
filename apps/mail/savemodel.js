// savemodel.js — saving Mail's accounts file from the Settings window, as plain logic (server/tests/mail_save_model_test.mjs).
//
// lord-server refuses an AI agent's change to most of that file (brokermail.c: error code hands.refused), and a save can
// fail for other reasons. The window must say so instead of looking as if it had worked (QA ws216):
//
//   trySave(fn, report)   runs fn (it may throw or return a promise) → true when it saved; false after report(error).
//                         A save that went well reports null, which clears what an earlier one said.
//   isRefused(e)          the error is lord-server's "only the person" refusal
export const isRefused = (e) => !!e && (e.code === 'hands.refused' || e.message === 'hands.refused');

export async function trySave(fn, report) {
  try {
    await fn();
  } catch (e) {
    report(e || new Error('save failed'));
    return false;
  }
  report(null);
  return true;
}
