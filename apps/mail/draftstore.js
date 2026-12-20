// draftstore.js — the recovery copies of the compose windows (draftmodel.js has the rules; docs/MAIL.md "Drafts never
// lose text"). lord-maild keeps them in its cache, sealed like the rest (requests recovery-put, recovery-list and
// recovery-del: recovery/<slot>); here, which slots the open windows of this process use.
import { mailRequest } from '@lordos/sdk';
import { pickSlot, recoveryOffers, RECOVERY_SLOTS } from './draftmodel.js';

const active = new Set();        // the slots of the compose windows open now
let chain = Promise.resolve();   // one window claims at a time

export const listRecovery = async () => { try { return (await mailRequest('recovery-list', {})).items || []; } catch (e) { return []; } };

// A slot for a window's copy: the one it already has (a recovered draft's), a free one, else the oldest copy's.
export function claimSlot(mine = null) {
  if (Number.isInteger(mine) && mine >= 0 && mine < RECOVERY_SLOTS) { active.add(mine); return Promise.resolve(mine); }
  const p = chain.then(async () => {
    const items = await listRecovery();
    const now = Date.now();
    const slot = pickSlot([...items.filter((it) => !active.has(it.slot)), ...[...active].map((s) => ({ slot: s, data: { at: now } }))], null);
    active.add(slot);
    return slot;
  });
  chain = p.catch(() => {});
  return p;
}
export const releaseSlot = (slot) => { active.delete(slot); };
export const putRecovery = (slot, entry) => mailRequest('recovery-put', { slot, data: entry });
// true: lord-maild removed it (or it was not there); false: the request failed and the copy may still be there
export const dropRecovery = (slot) => mailRequest('recovery-del', { slot }).then(() => true, () => false);
// what Mail offers when it opens: the copies no open window owns
export const pendingRecovery = async () => recoveryOffers(await listRecovery(), [...active]);
