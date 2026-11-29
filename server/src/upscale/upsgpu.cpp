// upsgpu.cpp — the few ncnn calls lord-upscale needs that ncnn's C API doesn't have: which Vulkan device to use, its
// name and its memory. Only lord-upscale links it (src/doc/h_upscale.c). Called after the sandbox is on: the Vulkan
// loader (dlopen'd by ncnn's own simplevk) and Mesa see only the render nodes, /dev/dri's names and the parts of /sys
// and /etc/vulkan the sandbox lets them read (helper.c, LORD_HELPER_UPSCALE).
#include "cpu.h"
#include "gpu.h"

#include <stddef.h>

extern "C" int ups_gpu_pick(char *name, size_t n, long *budget_mb) {
    int count = ncnn::get_gpu_count();
    int best = -1, rank = 9;
    for (int i = 0; i < count; i++) {
        // 0 discrete, 1 integrated, 2 virtual; 3 is a CPU (llvmpipe), slower than ncnn's own CPU path: never chosen
        int t = ncnn::get_gpu_info(i).type();
        int r = t == 0 ? 0 : t == 1 ? 1 : t == 2 ? 2 : 9;
        if (r < rank) { rank = r; best = i; }
    }
    if (best < 0) return -1;
    if (name && n) {
        // the driver's text: letters, digits, spaces and . - _ + / ( ) only (it goes into JSON as it is), up to its first " (" (lord-server checks it again)
        const char *s = ncnn::get_gpu_info(best).device_name();
        size_t k = 0;
        for (; s && s[k] && k + 1 < n && k < 80; k++) {
            if (s[k] == ' ' && s[k + 1] == '(') break;
            char c = s[k];
            int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '.' ||
                     c == '-' || c == '_' || c == '+' || c == '/' || c == '(' || c == ')';
            name[k] = ok ? c : '?';
        }
        name[k] = 0;
    }
    if (budget_mb) {
        ncnn::VulkanDevice *d = ncnn::get_gpu_device(best);
        *budget_mb = d ? (long)d->get_heap_budget() : 0;
    }
    return best;
}

extern "C" void ups_gpu_done(void) { ncnn::destroy_gpu_instance(); }

// ncnn reads the processor's facts (/proc/cpuinfo, /proc/self/auxv, /sys/devices/system/cpu) the first time it is
// asked and keeps them; the sandbox hides /proc, so it is asked before the lockdown. Without this it saw one processor
// and ran every job on a single thread. Returns the count it will use.
extern "C" int ups_cpu_warm(void) {
    ncnn::get_physical_big_cpu_count();
    return ncnn::get_cpu_count();
}
