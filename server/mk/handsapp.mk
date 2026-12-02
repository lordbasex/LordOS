# What an app may tell Hands' events bus (src/hands/handsapp.c, docs/HANDS.md "App events"; step 5 of the Hands plan): the
# closed vocabulary per app, checked in lord-server for the broker's BOP_HANDS_EVENT and for lord.hands.appEvent. libc only.
HANDSAPP_OBJ := build/obj/hands/handsapp.o
$(HANDSAPP_OBJ): src/hands/handsapp.h src/hands/handsev.h
build/lord-server: $(HANDSAPP_OBJ)
build/obj/sec/brokersrv.o build/obj/ui/js_hands.o: src/hands/handsapp.h

# the table's checks (a wrong app, an unknown kind, a detail that looks like content, the rate limit, Hands off), under ASan and UBSan
test: build/handsapp-test
build/handsapp-test: tests/handsapp_test.c src/hands/handsapp.c src/hands/handsev.c src/hands/handsapp.h src/hands/handsev.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -o $@ tests/handsapp_test.c src/hands/handsapp.c src/hands/handsev.c
	./$@ || { rm -f $@; exit 1; }
