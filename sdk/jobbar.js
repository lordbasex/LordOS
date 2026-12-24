// jobbar.js — what the bar of a copy or a move says (Files' status bar and the skins'), no screen: how much of it is
// written, that a slow disk is still at it, and that a cancel was heard. Pure (tests: server/tests/jobbar_test.mjs).

export const STILL_MS = 4000;                // nothing more written for this long: the disk is still writing
export const CANCEL_WAIT_MS = 3000;          // a cancel that takes longer than this says what it waits for

// lord.fs.jobs() with when each job last went on and when its cancel was pressed: { ...job, cancelling, cancelAt, movedAt }
export function createJobTrack(now = () => Date.now()) {
  const seen = new Map();                    // id → { bytes, movedAt, cancelAt }
  return {
    // the ✕ of a job: false when it was pressed before
    cancel(id) {
      const s = seen.get(id) || { bytes: -1, movedAt: now(), cancelAt: 0 };
      if (s.cancelAt) return false;
      s.cancelAt = now();
      seen.set(id, s);
      return true;
    },
    see(jobs) {
      const t = now();
      for (const id of [...seen.keys()]) if (!jobs.some((j) => j.id === id)) seen.delete(id);
      return jobs.map((j) => {
        let s = seen.get(j.id);
        if (!s) { s = { bytes: -1, movedAt: t, cancelAt: 0 }; seen.set(j.id, s); }
        if (j.bytes !== s.bytes) { s.bytes = j.bytes; s.movedAt = t; }
        if (j.cancelling && !s.cancelAt) s.cancelAt = t;
        return { ...j, cancelling: !!s.cancelAt, cancelAt: s.cancelAt, movedAt: s.movedAt };
      });
    },
  };
}

// → { label, detail, fraction, cancelling } or null. label: what is done, with its name; detail: how it goes ('' at the start)
export function jobBar(job, { t, formatBytes, basename, now = Date.now() }) {
  if (!job) return null;
  const fraction = job.total > 0 ? Math.min(1, job.bytes / job.total) : 0;
  if (job.cancelling) {
    return { label: t('files.job.cancelling'), detail: now - job.cancelAt > CANCEL_WAIT_MS ? t('files.job.cancelWait') : '', fraction, cancelling: true };
  }
  const detail = [];
  if (job.total > 0) detail.push(t('files.job.progress', { done: formatBytes(Math.min(job.bytes, job.total)), total: formatBytes(job.total) }));
  // flushing: a move has copied everything and waits for the disk to have it, before the original is deleted
  if (job.flushing || (job.total > 0 && now - job.movedAt > STILL_MS)) detail.push(t('files.job.stillWriting'));
  return { label: t(job.move ? 'files.job.moving' : 'files.job.copying', { name: basename(job.src) }), detail: detail.join(' · '), fraction, cancelling: false };
}

// Why a job failed, in the person's language: its code line's byte counts as sizes. null for a cancel: the person asked for
// it, and the bar going away says it. text: errors.js errorText; parse: its parseCode.
export function jobErrorText(line, { text, parse, formatBytes }) {
  const p = parse(line);
  if (!p) return text(line);
  if (p.code === 'sys.errno' && p.params.errno === 'ECANCELED') return null;
  const params = { ...p.params };
  for (const k of ['need', 'free', 'keep', 'size', 'data']) if (/^\d+$/.test(params[k] || '')) params[k] = formatBytes(Number(params[k]));
  return text({ code: p.code, params, message: line });       // (message: shown when the code has no text)
}
