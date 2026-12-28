# Sentinela (docs/SENTINELA.md): lord-server's side of the local model engine (src/llm/engine.c: started on demand,
# stopped when idle, its answers read on its own thread; facts.c: a process's origin), lord.sentinela
# (src/ui/js_sentinela.c), and lord-llm, the launcher that puts llama-server in its sandbox (launcher.c, llmjail.c).
# libc only: the engine is a separate program (LordOS's llama.cpp package), never linked into anything here.
LLM_SRV_SRC := src/llm/engine.c src/llm/agent.c src/llm/writing.c src/llm/textlang.c src/llm/alma.c src/ui/writebus.c src/llm/facts.c src/llm/evidence.c src/llm/blockwatch.c src/ui/js_sentinela.c
LLM_SRV_OBJ := $(LLM_SRV_SRC:src/%.c=build/obj/%.o)
$(LLM_SRV_OBJ): src/llm/engine.h src/llm/agent.h src/llm/writing.h src/llm/textlang.h src/llm/alma.h src/ui/writebus.h src/llm/llmjail.h src/llm/blockwatch.h src/ui/js_sentinela.h src/sec/json.h
build/lord-server: $(LLM_SRV_OBJ)
build/obj/ui/js.o: src/ui/js_sentinela.h

LLM_LAUNCHER_SRC := src/llm/launcher.c src/llm/llmjail.c src/sec/cgroup.c
all: build/lord-llm
build/lord-llm: $(LLM_LAUNCHER_SRC) src/llm/llmjail.h src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(LLM_LAUNCHER_SRC)
	chmod g-w $@

# the engine with a stand-in for llama-server in the real sandbox: the socket, every escape refused, idling, facts
test: build/llm-engine-test
build/llm-fake-engine: tests/llm_fake_engine.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $<
	chmod g-w $@
# lord-llm built to fail closed (tests only, never installed): a kernel without Landlock's scoping, a refused rule
build/lord-llm-abi5: $(LLM_LAUNCHER_SRC) src/llm/llmjail.h src/sec/cgroup.h
	$(CC) $(CPPFLAGS) -DLLMJAIL_FAKE_ABI=5 $(CFLAGS) $(WARN) -std=c11 -o $@ $(LLM_LAUNCHER_SRC)
	chmod g-w $@
build/lord-llm-norule: $(LLM_LAUNCHER_SRC) src/llm/llmjail.h src/sec/cgroup.h
	$(CC) $(CPPFLAGS) -DLLMJAIL_FAIL_MODEL_RULE $(CFLAGS) $(WARN) -std=c11 -o $@ $(LLM_LAUNCHER_SRC)
	chmod g-w $@
LLM_TEST_SRC := tests/llm_engine_test.c src/llm/llmjail.c src/llm/engine.c src/llm/agent.c src/llm/writing.c src/llm/textlang.c src/llm/facts.c src/llm/evidence.c src/llm/blockwatch.c src/sec/json.c src/pkg/crypto.c
build/llm-engine-test: $(LLM_TEST_SRC) src/llm/agent.h src/llm/writing.h src/llm/textlang.h src/llm/blockwatch.h src/llm/engine.h src/llm/llmjail.h src/sec/json.h build/lord-llm build/llm-fake-engine build/lord-llm-abi5 build/lord-llm-norule
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ $(LLM_TEST_SRC) -lpthread
	./$@ || { rm -f $@; exit 1; }

# ✨ AI Writing's prompts on the real engine and model (tests/writing_real_check.c): by hand, minutes on two threads;
# prints each test sentence's answer (docs/AI.md "Writing")
build/writing-real-check: tests/writing_real_check.c src/llm/writing.c src/llm/textlang.c src/llm/writing.h src/llm/textlang.h src/sec/json.c src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/writing_real_check.c src/llm/writing.c src/llm/textlang.c src/sec/json.c

# the alma command (src/cli/alma.c, docs/AI.md "Writing from the terminal"; awaiting the maintainer's approval): ✨ AI
# Writing from the terminal through the session's lord-server (org.lordos.Writing1, src/ui/writebus.c). libc only.
# Installed as /usr/lib/lordos/bin/alma with /usr/bin/alma a link to it (tools/iso/mkdeb.sh).
ALMA_SRC := src/cli/alma.c src/llm/alma.c src/llm/writing.c src/llm/textlang.c src/cli/mcli.c src/vault/dbus.c src/sec/json.c
all: build/alma
build/alma: $(ALMA_SRC) src/llm/alma.h src/llm/writing.h src/llm/textlang.h src/cli/mcli.h src/vault/dbus.h src/sec/json.h src/web/weblangid.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ $(ALMA_SRC)

# its pure parts and the bus service's (verbs, languages, text checks, the terminal-safe stream, the model picked,
# Read's states), under ASan and UBSan; then the command against a private bus and a stand-in lord-server
test: build/alma-test
build/alma-test: build/alma tests/alma_test.c src/llm/alma.c src/llm/writing.c src/llm/textlang.c src/ui/writebus.c src/vault/dbus.c src/sec/json.c src/llm/alma.h src/ui/writebus.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 -o $@ tests/alma_test.c src/llm/alma.c src/llm/writing.c src/llm/textlang.c src/ui/writebus.c src/vault/dbus.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }

# a writing action's request, printed (tests/mail_label_eval.mjs: "Label with Alma" measured with the real model, by hand)
build/writing-body: tests/writing_body.c src/llm/writing.c src/llm/textlang.c src/llm/writing.h src/llm/textlang.h src/sec/json.c src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/writing_body.c src/llm/writing.c src/llm/textlang.c src/sec/json.c -lm
# the request of Alma's Hands job, printed (tests/alma_eval.mjs: the evaluation with the real engine and model, by hand)
build/alma-agent-body: tests/alma_agent_body.c src/llm/agent.c src/llm/agent.h src/sec/json.c src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/alma_agent_body.c src/llm/agent.c src/sec/json.c

# which language a text is written in (src/llm/textlang.c, #677), under ASan and UBSan
test: build/textlang-test
build/textlang-test: tests/textlang_test.c src/llm/textlang.c src/llm/textlang.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 -o $@ tests/textlang_test.c src/llm/textlang.c
	./$@ || { rm -f $@; exit 1; }
