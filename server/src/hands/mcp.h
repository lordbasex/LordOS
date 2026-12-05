/* mcp.h — lordos-mcp's pure parts (cli/lordosmcp.c, docs/HANDS.md): the MCP tools' list, what a D-Bus error from
 * org.lordos.Hands1 tells the agent, a screenshot's pixels back to the desktop's logical points, base64, and the GIF a
 * recording is exported as. Tested by tests/hands_mcp_test.c. */
#ifndef LORD_HANDS_MCP_H
#define LORD_HANDS_MCP_H

#include "hands.h"
/* how long lordos-mcp waits for one call's answer: longer than the approval card's wait (hands.h) */
#define MCP_CALL_MS (HANDS_APPROVE_MS + HANDS_CALL_SLACK_MS)
/* the sentence for a call lord-server did not answer in MCP_CALL_MS, though it is there (never "no session") */
const char *mcp_noanswer_text(int timed_out, char *buf, size_t n);
#include <stddef.h>
#include <stdint.h>

#define MCP_PROTOCOL "2025-06-18"

/* tools/list's result: {"tools":[…]} with each tool's name, description and JSON Schema (static text) */
const char *mcp_tools_json(void);
/* the same for a connection at `level` (HANDS_L_*): only the tools its level allows (hands.h "risk and levels"); at
 * readonly `computer` in its read-only form. HANDS_L_FULL or 0 (not known yet): every tool. Static or cached text. */
const char *mcp_tools_json_level(int level);
/* a tool's declared risk (HANDS_R_*); HANDS_R_NONE for a name that isn't a tool */
int mcp_tool_risk(const char *name);
/* 0 when every tool of the list has a declared risk and every declared tool is in the list; -1 otherwise */
int mcp_tools_selfcheck(void);
/* the kind of a failed call for a program: "policy", "approval", "person-only", "obscured", "stale-ref", "user-active"… */
const char *mcp_error_kind(const char *error, const char *word);

/* the agent-facing sentence for a D-Bus error name (and its closed word): never the person's data */
const char *mcp_error_text(const char *error, const char *word, char *buf, size_t n);

/* handoff's answer for the agent from lord-server's {"result","reason","seconds"} (done, detected, stopped, timeout):
 * closed words and numbers only */
const char *mcp_handoff_text(const char *json, char *buf, size_t n);

/* open_app's answer when no app answers to that name (the agent's text echoed as mcp_empty_text does) */
const char *mcp_no_app_text(const char *app, char *buf, size_t n);

/* a tool's answer when lord-server sent back nothing: "find" says no ref matched the query (echoed, the agent's own text:
 * at most 64 bytes, printable, cut at a character), "read_app_log" no line (matching its pattern), any other "done" */
const char *mcp_empty_text(const char *tool, const char *arg, char *buf, size_t n);

/* the last screenshot: what logical area it showed and its size; a point of it back on the desktop */
typedef struct { double x, y, w, h; int width, height, valid; } McpShot;
void mcp_shot_from_json(McpShot *s, const char *meta);
/* (px, py) in the screenshot → logical; without a screenshot, the point is already logical */
void mcp_map_point(const McpShot *s, double px, double py, double *lx, double *ly);

/* base64 of n bytes into out (malloc'd, NUL-terminated) */
char *mcp_base64(const uint8_t *p, size_t n);

/* ---- a recording (record start/stop/export) as an animated GIF ---- */
typedef struct { uint8_t *rgb; int w, h; } McpFrame;
/* frames (RGB, each at most 1024 × 1024, all fitted to the first's size) as a GIF89a, looping, delay_cs a frame;
 * malloc'd, its size in *len; NULL on failure */
uint8_t *mcp_gif(const McpFrame *f, int n, int delay_cs, size_t *len);

/* A recording's export: a bare file name (letters, digits, space, . _ -, 1 to 100 bytes, ending in .gif, not starting
 * with a dot), never a path. 1 ok. */
int mcp_export_name_ok(const char *name);
/* (step 3 of the Hands plan) the token of the person's grant, as lord-server left it for this account's lordos-mcp in
 * <home>/.local/state/lordos/hands/token (hands/handsgrant.h): MCP_TOKEN_HEX lowercase hex digits and a line break, a
 * regular file of this user that nobody else can read. 0 with it in out (n > MCP_TOKEN_HEX), -1 none or not such a file */
#define MCP_TOKEN_HEX 64
int mcp_token_read(const char *home, char *out, size_t n);
/* computer screenshot/zoom's save: the PNG's file name for what the agent gave ("login screen" or "login screen.png" →
 * "login screen.png"; the same rules as a recording's name, ending in .png). 0 ok, -1 not a bare name. */
int mcp_shot_save_name(const char *save, char *out, size_t n);
/* (a .gif recording or a .png screenshot) writes d as a NEW file name in <home>/Pictures/LordOS QA (each folder made if missing and opened O_DIRECTORY |
 * O_NOFOLLOW, the file O_CREAT | O_EXCL | O_NOFOLLOW, 0600): the only place lordos-mcp writes. 0 with its path in out,
 * -1 (errno) otherwise. */
int mcp_write_export(const char *home, const char *name, const uint8_t *d, size_t n, char *out, size_t on);
#define MCP_EXPORT_DIR "Pictures/LordOS QA"

/* A call answered "Denied" on a connection that had been let in: nobody denied anything, lord-server no longer knows the
 * connection (the person's Resume after a Stop or their unlock forgot it, hands.c stopped_forget; or lord-server
 * started again). 1: say Hello again and make the call once more; what that Hello answers is then the truth (let in by
 * the grant's token, asking, or really denied). 0 for Hello itself, for a connection not yet let in and for any other
 * error. (QA ws224, F1: the first call after it said "The person denied access to this computer".) */
int mcp_forgotten(const char *error, const char *member, int granted);

/* MCP's JSON text helpers: a string quoted for JSON (malloc'd) */
char *mcp_quote(const char *s);

#endif
