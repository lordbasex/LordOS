/* wlreclaim.h — memory back from apps whose windows have all been out of sight for a long time (docs/WEBAPPS.md "Out
 * of sight: memory"; sec/cgroup.h "reclaim", approved by the maintainer on 2026-12-06). */
#ifndef LORD_WL_WLRECLAIM_H
#define LORD_WL_WLRECLAIM_H

/* each loop turn; acts once a minute */
void wlreclaim_tick(double now_ms);

#endif
