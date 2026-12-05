#!/bin/sh
# qa-lord-server.sh — what tests/qa_note/qa_session.py gives lordos-mcp as its lord-server (LORDOS_MCP_SERVER; a test
# tool, never installed): the private demo home lordos-mcp just made is seeded from $QA_SEED when given (an accounts
# file for Mail, a settings.json with "theme"…), then build/lord-server-test starts with the same arguments. Only that
# temporary home is written.
[ -n "$QA_SEED" ] && [ -d "$QA_SEED" ] && cp -a "$QA_SEED/." "$HOME/"
exec "$(dirname "$0")/../../build/lord-server-test" "$@"
