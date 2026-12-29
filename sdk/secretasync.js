// secretasync.js — the answer of a keyring read lord-server did not wait for (docs/TEXT-INPUT-SECRET.md "Reads that
// do not stall lord-server"). No React here: sdk/mail.js uses it too.
//
// A keyring read lord-server did not wait for (lord.secret.keepSaved, lord.mail.authKept: what starts by itself while
// lord-vault may be deriving a key): its answer, a closed word and a token, never text.
const asyncWaits = new Map();
globalThis.__lordSecretAsync = (id, word, token) => {
  const w = asyncWaits.get(id);
  if (!w) return;
  asyncWaits.delete(id);
  clearTimeout(w.timer);
  w.resolve({ word: String(word), token: Number(token) || 0 });
};
// secretAnswer(id, ms, over) → Promise<{ word, token }>; id 0 (not asked): { word: 'failed', token: 0 }; no answer in ms (40 s): over
export function secretAnswer(id, ms = 40000, over = 'failed') {
  if (!(id > 0)) return Promise.resolve({ word: 'failed', token: 0 });
  return new Promise((resolve) => {
    const timer = setTimeout(() => { asyncWaits.delete(id); resolve({ word: over, token: 0 }); }, ms);
    asyncWaits.set(id, { resolve, timer });
  });
}
