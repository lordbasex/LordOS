/* jobq.c — the pure rules behind a mailbox that answers at once (maild.h; tests/mail_test.c): which waiting jobs a
 * long sync lets through between two batches, which queued body downloads a newer one replaces, which messages are on
 * their way out of a folder, and which bodies are worth fetching before the person asks. No locks, no files, no
 * network: the callers (maild.c, store.c, imap.c, msgview.c) hold the queue's or the cache's lock. */
#include "maild.h"

int job_is_sync(int kind) { return kind == J_SYNC_ALL || kind == J_SYNC_FOLDER || kind == J_DAV_SYNC || kind == J_IMPORT || kind == J_EXPORT; }

/* The first waiting job of at least min_prio, out of the queue; with_sync 0 leaves the jobs that sync a folder
 * themselves where they are (they are never run inside another sync). The queue is kept by priority, so the search
 * ends at the first job below min_prio. */
Job *job_take(Job **head, int min_prio, int with_sync) {
    for (Job **p = head; p && *p && (*p)->prio >= min_prio; p = &(*p)->next) {
        Job *j = *p;
        if (!with_sync && job_is_sync(j->kind)) continue;
        *p = j->next;
        j->next = NULL;
        return j;
    }
    return NULL;
}

int sync_all_takes(const char *special, int noselect, int opened) {
    if (noselect) return 0;
    return opened || !special || strcmp(special, "all");
}

size_t sync_part(size_t want, int nested) { return nested && want > SYNC_NESTED_FIRST ? SYNC_NESTED_FIRST : want; }

int sync_save_every(int n) { return n < 2500 ? 1 : n > 250000 ? 101 : 1 + n / 2500; }

const char *folder_sync_state(int syncing, int failed, int synced, uint32_t uidvalidity) {
    return syncing ? "run" : failed ? "failed" : synced || uidvalidity ? "done" : "none";
}

int acct_status_same(const char *had, const char *had_error, int told, const char *status, const char *error) {
    return told && had && had_error && status && error && !strcmp(had, status) && !strcmp(had_error, error);
}

int folder_view_changed(uint32_t ver0, int n0, int unread0, int synced0, uint32_t ver, int n, int unread, int synced) {
    return ver != ver0 || n != n0 || unread != unread0 || synced != synced0;
}

int reconnect_wait(int fails) {
    if (fails <= 0) return 0;
    int s = 5;
    for (int i = 1; i < fails && s < 300; i++) s *= 2;
    return s > 300 ? 300 : s;
}

/* The bodies queued ahead for the neighbourhood of the last opened message (no request waits for them: req 0, at
 * JOB_PREFETCH) leave the queue when the person opens another one: only the newest neighbourhood is worth fetching.
 * They come out as a list for the caller to free. → how many. */
int job_drop_prefetch(Job **head, Job **dropped) {
    int n = 0;
    for (Job **p = head; p && *p;) {
        Job *j = *p;
        if (j->kind == J_FETCH_BODY && !j->req && j->prio == JOB_PREFETCH) { *p = j->next; j->next = *dropped; *dropped = j; n++; }
        else p = &j->next;
    }
    return n;
}

static Msg *msg_at(Msg *msgs, int n, uint32_t uid) {         /* sorted by uid, as a folder keeps them */
    int lo = 0, hi = n;
    while (lo < hi) { int mid = (lo + hi) / 2; if (msgs[mid].uid < uid) lo = mid + 1; else hi = mid; }
    return lo < n && msgs[lo].uid == uid ? &msgs[lo] : NULL;
}

/* A move or a delete was asked for (on) or the server did not do it (off): F_LEAVING on those messages, and *unread
 * (the folder's count of messages neither read nor leaving) follows. → how many changed. */
int msgs_leaving(Msg *msgs, int n, const uint32_t *uids, int nuids, int on, int *unread) {
    int changed = 0;
    for (int i = 0; msgs && uids && i < nuids; i++) {
        Msg *m = msg_at(msgs, n, uids[i]);
        if (!m || !(m->flags & F_LEAVING) == !on) continue;
        if (on) m->flags |= F_LEAVING; else m->flags &= ~(uint64_t)F_LEAVING;
        if (!(m->flags & F_SEEN) && unread) *unread += on ? -1 : 1;
        changed++;
    }
    return changed;
}

/* The bodies worth having before the person asks: the messages beside `uid` in its folder (the one below first,
 * then the one above, then further down: reading goes down a list more than up), not downloaded yet, not on their way
 * out, at most max_size bytes each. */
int msgs_neighbours(const Msg *msgs, int n, uint32_t uid, uint32_t max_size, uint32_t *out, int max) {
    static const int step[] = { -1, 1, -2, -3, 2 };
    int at = 0, hi = n;
    while (msgs && at < hi) { int mid = (at + hi) / 2; if (msgs[mid].uid < uid) at = mid + 1; else hi = mid; }
    if (!msgs || at >= n || msgs[at].uid != uid) return 0;
    int k = 0;
    for (size_t s = 0; s < sizeof step / sizeof step[0] && k < max; s++) {
        int i = at + step[s];
        if (i < 0 || i >= n) continue;
        const Msg *x = &msgs[i];
        if (x->body || (x->flags & F_GONE) || x->size > max_size) continue;
        out[k++] = x->uid;
    }
    return k;
}
