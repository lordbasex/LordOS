/* mailimpc.h — lord-server's side of Mail's import (docs/MAIL.md "Import and export"): runs lord-mailimport for one
 * chunk of a file lord-maild sent (MR_IMPORT), reads its answer strictly and returns the frames as a sealed memfd. */
#ifndef LORD_MAIL_MAILIMPC_H
#define LORD_MAIL_MAILIMPC_H

#include "mailimpp.h"

int mailimp_helper_path(char *out, size_t cap);
/* 0 with *ans and *frames_fd (sealed, read from the start; -1 when nothing came), -1 on failure (ans->error set) */
int mailimp_run(const char *helper, int fmt, uint64_t cursor, uint64_t max, int file_fd, MiResult *ans, int *frames_fd);

#endif
