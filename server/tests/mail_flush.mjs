// mail_flush.mjs — what Mail's scenes wait for after each action, over the made-up lord-maild of
// tests/mail_window_scene/pre.js: React's work, a moment for the window's own timers, and every answer the made-up
// lord-maild has ready. sdk/mail.js takes those from it every 12 ms, and an answer often makes the next request (the keys,
// then the recipients' ones, then the message). A fixed 30 ms was enough only while the computer was quick: on a busy one
// both timers came late together, one answer was taken instead of two, and the scene looked before the window knew its keys
// (mail-compose-scene, 2026-12-24). An answer a scene holds back (fail.hold) isn't waited for.
const turns = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
export const flush = async () => {
  await turns();
  await new Promise((res) => setTimeout(res, 30));
  await turns();
  for (let i = 0; i < 500 && globalThis.__mailFake && !globalThis.__mailFake.idle(); i++) {
    await new Promise((res) => setTimeout(res, 12));
    await turns();
  }
};
