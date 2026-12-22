/* conffile.h — one value of a KEY=value file of /etc (session.conf, default/locale, default/keyboard, locale.conf), read
 * the same way everywhere (tests/conffile_test.c).
 *
 * lord-sessiond decides with these files (who signs in by itself, the language of a session) and Settings shows them, so
 * both must read the same value. The rules, which are what lord-sessiond always did at boot:
 *   - the key starts its line, right before the '=': "# KEY=x", " KEY=x", "MY_KEY=x" and "KEY = x" are not it;
 *   - one quote before the value is skipped, and the value goes on while its bytes are letters, digits or one of ",._@-"
 *     (a comment, a space, a '\r' or the closing quote ends it);
 *   - the last line with the key wins, as in a shell, also when it is empty ("AUTOLOGIN=" turns an earlier one off).
 * There are no drop-in folders for these files. */
#ifndef LORD_CONFFILE_H
#define LORD_CONFFILE_H

#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CONF_FILE_MAX 16384

/* key's value in text (a string) → out ("" without one). 1 when the text has the key, even empty. */
static inline int conf_value(const char *text, const char *key, char *out, size_t n) {
    size_t kl = strlen(key);
    int found = 0;
    if (n) out[0] = 0;
    for (const char *p = text; n && p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL) {
        if (strncmp(p, key, kl) || p[kl] != '=') continue;
        const char *v = p + kl + 1;
        if (*v == '"' || *v == '\'') v++;
        size_t k = 0;
        for (; k + 1 < n; k++) {
            char c = v[k];
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c && strchr(",._@-", c)))) break;
            out[k] = c;
        }
        out[k] = 0;
        found = 1;
    }
    return found;
}

/* The same from a file: a regular one, at most CONF_FILE_MAX bytes of it. follow: 1 for a file of /etc, where Debian 13
 * makes /etc/default/locale a link to /etc/locale.conf; 0 for one in a person's home read as root, where a link could
 * name any file. 0 (and "") when it can't be read or has no such key. */
static inline int conf_file_value(const char *path, const char *key, int follow, char *out, size_t n) {
    static const int flags = O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY;
    struct stat st;
    char buf[CONF_FILE_MAX + 1];
    if (n) out[0] = 0;
    int fd = open(path, follow ? flags : flags | O_NOFOLLOW);
    if (fd < 0) return 0;
    size_t len = 0;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode))
        for (ssize_t r; len < CONF_FILE_MAX && (r = read(fd, buf + len, CONF_FILE_MAX - len)) > 0;) len += (size_t)r;
    close(fd);
    buf[len] = 0;
    return conf_value(buf, key, out, n);
}

#endif
