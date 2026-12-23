# Several displays and HiDPI (docs/DISPLAYS.md): the layout math of the global logical space
# (src/outputs.c) is linked into lord-server and tested on its own.
build/lord-server: build/obj/outputs.o
build/obj/outputs.o: src/outputs.h
test: build/outputs-test
build/outputs-test: tests/outputs_test.c src/outputs.c src/outputs.h src/canvas.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/outputs_test.c src/outputs.c -lm
	./$@ || { rm -f $@; exit 1; }

ifeq ($(GPU),1)
# A full-screen app's buffer shown directly, and every way the driver can refuse it (#573): the real gpu.c and kms.c
# against a model of the kernel's GEM handles and of Mesa's GBM, failures injected. With a render node as its argument it
# uses the real Mesa, offscreen (tests/run_suites.sh). gpu.c is included by the test.
SCANOUT_WRAP := -Wl,--wrap=ioctl -Wl,--wrap=gbm_bo_import -Wl,--wrap=gbm_bo_destroy -Wl,--wrap=gbm_bo_get_handle_for_plane
test: build/scanout-test
build/scanout-test: tests/scanout_test.c src/gpu/gpu.c src/gpu/gscissor.c src/kms.c src/canvas.c src/par.c src/media/nv12.c src/gpu/gpu.h src/kms.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/scanout_test.c src/gpu/gscissor.c src/kms.c src/canvas.c src/par.c \
	    src/media/nv12.c $(SCANOUT_WRAP) $(LDLIBS)
	./$@ || { rm -f $@; exit 1; }
endif
