/* lord_pkexec.c — /usr/bin/pkexec on LordOS (a link; the real one is /usr/bin/pkexec.distrib, by
 * dpkg-divert). It has no privilege and sees no secret: it asks the session's agent to answer for the
 * process that called it (hw/pkagent.c says why) and becomes the real pkexec, same pid, arguments and
 * environment. If anything fails it still does, and pkexec reports what it always did. From a terminal
 * it asks nothing, as pkexec's own text prompt works there, unless that prompt was turned off with
 * --disable-internal-agent: then LordOS's prompt answers, or nothing would (issue #293; pkexecargs.h). */
#include "pkclient.h"
#include "pkexecargs.h"

#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#define REAL "/usr/bin/pkexec.distrib"

int main(int argc, char **argv) {
    int tty = open("/dev/tty", O_RDONLY | O_CLOEXEC | O_NOCTTY);
    if (tty >= 0) close(tty);
    if (pkx_use_agent(tty >= 0, pkx_internal_disabled(argc, argv))) {
        /* pkexec's subject is its parent, or itself when that parent was init */
        pid_t ppid = getppid();
        (void)pkclient_ask(ppid == 1 ? getpid() : ppid, 0, 3000);
    }
    execv(REAL, argv);
    perror("pkexec");
    return 127;
}
