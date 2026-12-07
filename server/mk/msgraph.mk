# Microsoft Graph for Mail (Mail roadmap stage 5, docs/MAIL.md "Microsoft accounts in full"; approved by the maintainer
# on 2026-11-30: lord-maild reaches graph.microsoft.com:443 for a Microsoft sign-in account with "graph": true).
# graph.c is lord-maild's client (network, its own thread), graphp.c the pure part every hostile answer goes through.
GRAPH_LMD := src/mail/graph.c src/mail/graphp.c
LMD_SRC += $(GRAPH_LMD)
build/lord-maild: $(GRAPH_LMD) src/mail/graph.h src/mail/graphp.h

# the converters, the link check, rules, automatic replies and scheduled send's pieces, with a fuzz loop over hostile answers
test: build/graph-test
build/graph-test: tests/graph_test.c src/mail/graphp.c src/mail/graphp.h $(MAIL_PARSE) $(MAIL_HDR) src/doc/wire.c src/sec/json.c src/ui/tzif.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/graph_test.c src/mail/graphp.c $(MAIL_PARSE) src/doc/wire.c src/sec/json.c src/ui/tzif.c -lm
	./$@ || { rm -f $@; exit 1; }
build/graph-test-asan: tests/graph_test.c src/mail/graphp.c src/mail/graphp.h $(MAIL_PARSE) $(MAIL_HDR) src/doc/wire.c src/sec/json.c src/ui/tzif.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer $(WARN) -std=c11 -o $@ tests/graph_test.c src/mail/graphp.c $(MAIL_PARSE) src/doc/wire.c src/sec/json.c src/ui/tzif.c -lm
	./$@
mail-asan: build/graph-test-asan

# the Mail app's Microsoft settings model (apps/mail/msmodel.js)
test: msgraph-js
.PHONY: msgraph-js
msgraph-js:
	@node tests/mail_ms_model_test.mjs
