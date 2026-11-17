/* vmgate_test.c — the decisions behind sharing LordOS's clipboard with a VMware host (src/wl/vmgate.c, GitHub #76):
 * DMI, the binaries' owner and mode, the agent's command line, /proc/<pid>/status, who may get the clipboard and
 * when the agent may be started. */
#include "../src/wl/vmgate.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)
#define CMD(lit) vmg_cmdline_ok(lit, sizeof lit - 1)       /* a literal with its NULs, without C's last one */
#define DMI(lit) vmg_dmi_vmware(lit, sizeof lit - 1)

static VmgFacts good(void) {
    VmgFacts f = { 0 };
    f.enabled = 1;
    f.guest = 1;
    f.agent_pid = 4242;
    f.status_ok = 1;
    f.st.ppid = 4242;
    for (int i = 0; i < 4; i++) f.st.uid[i] = 1000;
    f.my_uid = 1000;
    f.cmdline_ok = 1;
    f.vmtoolsd_ok = 1;
    f.exe = VMG_UNREADABLE;             /* what a real agent shows: started through the setuid wrapper */
    f.sandbox = VMG_SB_UNREADABLE;
    return f;
}

int main(void) {
    /* DMI: exactly VMware's vendor, with or without the newline sysfs adds */
    CHECK(DMI("VMware, Inc.\n"));
    CHECK(DMI("VMware, Inc."));
    CHECK(!DMI("VMware, Inc.\n\n"));
    CHECK(!DMI("VMware, Inc"));
    CHECK(!DMI("VMware"));
    CHECK(!DMI("vmware, inc.\n"));
    CHECK(!DMI("QEMU\n"));
    CHECK(!DMI("innotek GmbH\n"));
    CHECK(!DMI(" VMware, Inc.\n"));
    CHECK(!DMI("VMware, Inc. \n"));
    CHECK(!DMI("VMware, Inc.\0\n"));
    CHECK(!DMI(""));
    CHECK(!vmg_dmi_vmware(NULL, 0));

    /* binaries: regular, root's, not writable by group or others, executable; setuid is fine (the wrapper) */
    CHECK(vmg_root_binary(S_IFREG | 0755, 0));
    CHECK(vmg_root_binary(S_IFREG | 04755, 0));
    CHECK(vmg_root_binary(S_IFREG | 0555, 0));
    CHECK(!vmg_root_binary(S_IFREG | 0775, 0));
    CHECK(!vmg_root_binary(S_IFREG | 0757, 0));
    CHECK(!vmg_root_binary(S_IFREG | 04757, 0));
    CHECK(!vmg_root_binary(S_IFREG | 0755, 1000));
    CHECK(!vmg_root_binary(S_IFREG | 0644, 0));
    CHECK(!vmg_root_binary(S_IFDIR | 0755, 0));
    CHECK(!vmg_root_binary(S_IFLNK | 0777, 0));

    /* the agent's command line, as vmware-user-suid-wrapper (open-vm-tools 12.5) runs it */
    CHECK(CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0"));
    CHECK(CMD("vmtoolsd\0-n\0vmusr\0"));
    CHECK(CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0--blockFd\0003\0"));
    CHECK(CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0--uinputFd\0004\0"));
    CHECK(CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0--blockFd\0003\0--uinputFd\0004\0"));
    CHECK(CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0--blockFd\0001234567\0"));
    /* anything else */
    CHECK(!CMD("/usr/bin/vmtoolsd\0-n\0vmsvc\0"));                         /* the system service */
    CHECK(!CMD("/usr/bin/vmtoolsd\0"));
    CHECK(!CMD("/usr/bin/vmtoolsd\0-n\0"));
    CHECK(!CMD("/tmp/vmtoolsd\0-n\0vmusr\0"));
    CHECK(!CMD("./vmtoolsd\0-n\0vmusr\0"));
    CHECK(!CMD("/usr/bin/vmtoolsd \0-n\0vmusr\0"));
    CHECK(!CMD("/usr/bin/vmtoolsd -n vmusr"));                              /* a rewritten argv: one argument */
    CHECK(!CMD("/usr/bin/vmtoolsd -n vmusr\0"));
    CHECK(!CMD("/usr/bin/vmtoolsd\0-n\0vmusr"));                            /* not NUL-terminated */
    CHECK(!CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0\0"));                        /* an empty argument */
    CHECK(!CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0-b\0/tmp/x\0"));
    CHECK(!CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0--blockFd\0"));
    CHECK(!CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0--blockFd\0x\0"));
    CHECK(!CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0--blockFd\0-1\0"));
    CHECK(!CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0--blockFd\00012345678\0"));     /* 8 digits */
    CHECK(!CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0--blockFd\0003\0--blockFd\0003\0"));
    CHECK(!CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0--uinputFd\0004\0--blockFd\0003\0"));   /* the wrapper's order only */
    CHECK(!CMD("/usr/bin/vmtoolsd\0-n\0vmusr\0--blockFd\0003\0extra\0"));
    CHECK(!CMD("/usr/bin/vmtoolsd\0vmusr\0-n\0"));
    CHECK(!CMD("vmware-user\0-n\0vmusr\0"));
    CHECK(!CMD(""));
    CHECK(!vmg_cmdline_ok(NULL, 0));

    /* /proc/<pid>/status */
    VmgStatus st;
    static const char status[] = "Name:\tvmtoolsd\nUmask:\t0022\nState:\tS (sleeping)\nTgid:\t77\nNgid:\t0\nPid:\t77\n"
                                 "PPid:\t4242\nTracerPid:\t0\nUid:\t1000\t1000\t1000\t1000\nGid:\t1000\t1000\t1000\t1000\n";
    CHECK(!vmg_parse_status(status, sizeof status - 1, &st));
    CHECK(st.ppid == 4242 && st.uid[0] == 1000 && st.uid[1] == 1000 && st.uid[2] == 1000 && st.uid[3] == 1000);
    static const char mixed[] = "PPid:\t1\nUid:\t1000\t0\t0\t0\n";               /* still setuid root */
    CHECK(!vmg_parse_status(mixed, sizeof mixed - 1, &st));
    CHECK(st.ppid == 1 && st.uid[0] == 1000 && st.uid[1] == 0);
    static const char no_uid[] = "PPid:\t1\n";
    CHECK(vmg_parse_status(no_uid, sizeof no_uid - 1, &st));
    static const char no_ppid[] = "Uid:\t1\t1\t1\t1\n";
    CHECK(vmg_parse_status(no_ppid, sizeof no_ppid - 1, &st));
    static const char short_uid[] = "PPid:\t1\nUid:\t1000\t1000\t1000\n";
    CHECK(vmg_parse_status(short_uid, sizeof short_uid - 1, &st));
    static const char extra_uid[] = "PPid:\t1\nUid:\t1000\t1000\t1000\t1000\t5\n";
    CHECK(vmg_parse_status(extra_uid, sizeof extra_uid - 1, &st));
    static const char twice[] = "PPid:\t1\nPPid:\t2\nUid:\t1\t1\t1\t1\n";
    CHECK(vmg_parse_status(twice, sizeof twice - 1, &st));
    static const char huge[] = "PPid:\t123456789012\nUid:\t1\t1\t1\t1\n";
    CHECK(vmg_parse_status(huge, sizeof huge - 1, &st));
    static const char tracer[] = "TracerPid:\t4242\nPPid:\t9\nUid:\t1\t1\t1\t1\n";   /* TracerPid is not PPid */
    CHECK(!vmg_parse_status(tracer, sizeof tracer - 1, &st) && st.ppid == 9);
    CHECK(vmg_parse_status(NULL, 0, &st));

    /* who may get the clipboard */
    VmgFacts f = good();
    CHECK(vmg_requestor_ok(&f));
    f.exe = VMG_MATCH; f.sandbox = VMG_SB_NO;                           /* an agent that can be looked at */
    CHECK(vmg_requestor_ok(&f));
    f = good(); f.enabled = 0;                CHECK(!vmg_requestor_ok(&f));     /* the setting off */
    f = good(); f.guest = 0;                  CHECK(!vmg_requestor_ok(&f));
    f = good(); f.agent_pid = 0;              CHECK(!vmg_requestor_ok(&f));     /* no keeper alive */
    f = good(); f.status_ok = 0;              CHECK(!vmg_requestor_ok(&f));
    f = good(); f.st.ppid = 1;                CHECK(!vmg_requestor_ok(&f));     /* not the keeper's child */
    f = good(); f.st.ppid = 4243;             CHECK(!vmg_requestor_ok(&f));
    f = good(); f.agent_pid = -1; f.st.ppid = -1; CHECK(!vmg_requestor_ok(&f));
    for (int i = 0; i < 4; i++) { f = good(); f.st.uid[i] = 0; CHECK(!vmg_requestor_ok(&f)); }   /* another uid, any of the four */
    f = good(); f.my_uid = 1001;              CHECK(!vmg_requestor_ok(&f));
    f = good(); f.cmdline_ok = 0;             CHECK(!vmg_requestor_ok(&f));
    f = good(); f.vmtoolsd_ok = 0;            CHECK(!vmg_requestor_ok(&f));     /* /usr/bin/vmtoolsd replaced */
    f = good(); f.exe = VMG_OTHER;            CHECK(!vmg_requestor_ok(&f));     /* another program */
    f = good(); f.exe = 7;                    CHECK(!vmg_requestor_ok(&f));
    f = good(); f.sandbox = VMG_SB_YES;       CHECK(!vmg_requestor_ok(&f));     /* sandboxed */
    f = good(); f.sandbox = 7;                CHECK(!vmg_requestor_ok(&f));
    f = good(); f.exe = VMG_MATCH; f.sandbox = VMG_SB_YES; CHECK(!vmg_requestor_ok(&f));
    CHECK(!vmg_requestor_ok(NULL));
    VmgFacts zero = { 0 };
    CHECK(!vmg_requestor_ok(&zero));

    /* when the agent may be started */
    CHECK(vmg_may_start(1, 1, 1, 1, 0));
    CHECK(!vmg_may_start(0, 1, 1, 1, 0));                               /* the setting off (the default) */
    CHECK(!vmg_may_start(1, 0, 1, 1, 0));                               /* not a VMware guest */
    CHECK(!vmg_may_start(1, 1, 0, 1, 0));                               /* no wrapper, or not root's */
    CHECK(!vmg_may_start(1, 1, 1, 0, 0));                               /* no X display */
    CHECK(!vmg_may_start(1, 1, 1, 1, 1));                               /* already running: once */

    if (fails) { printf("vmgate: %d checks failed\n", fails); return 1; }
    printf("vmgate: all checks passed\n");
    return 0;
}
