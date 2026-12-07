/* sigdetect.h — which part of a message a signature covers (docs/MAIL.md "Signatures"). Pure (no I/O), shared by
 * lord-maild (msgview.c) and tests/mail_test.c; the kinds and modes are mailsigp.h's.
 *
 * A signature vouches for the whole message only when it wraps the whole message: the root is a multipart/signed
 * (RFC 1847, 3156, 8551) or an opaque S/MIME signed-data, or the message is a single text/plain part that is a
 * clearsigned text with nothing but blank space around the armor. A signed part anywhere else (inside a
 * multipart/mixed next to unsigned parts, a forwarded message, a clearsigned block inside other text) is SIGD_PART:
 * Mail then says only that a part is signed, never that the message is, so unsigned text around a signed part can't
 * borrow its badge. A multipart/signed counts only with exactly two parts, the second a single part of the type its
 * protocol parameter names (RFC 1847); any other shape is not a signature. */
#ifndef LORD_MAIL_SIGDETECT_H
#define LORD_MAIL_SIGDETECT_H

#include "mime.h"

enum { SIGD_WHOLE = 1, SIGD_PART = 2 };

/* 0 when nothing is signed; else SIGD_WHOLE or SIGD_PART with the kind and mode (mailsigp.h), the signed part's index
 * (*pa) and the signature part's (*pb, -1 when it is inside the same part) */
int mime_sig_detect(const MimeMsg *mm, int *kind, int *mode, int *pa, int *pb);
/* a clearsigned text with only blank space before its first and after its last armor line, and one signed block */
int mime_clearsigned_alone(const char *t, size_t n);

#endif
