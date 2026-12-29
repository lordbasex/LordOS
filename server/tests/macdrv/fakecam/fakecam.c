/*
 * fakecam.c — a PCI device for QEMU that answers as the FaceTime HD chip (14e4:1570) of the Macs of 2013-2017 does, so that
 * the camera driver of drivers/mac/camera really runs in a virtual machine: registers, interrupts, the channels, frames
 * written by DMA, sleep. "early=on" sends interrupts while the driver reads the table of channels; "small=on" is the
 * 12-inch MacBook's sensor. A reset of its bus reaches it when it is behind a bridge. build.sh beside this file puts it in QEMU's source (GPL-2.0, as QEMU is).
 *
 * Everything here comes from reading the driver (facetimehd, GPL-2.0), not from a Mac or from Apple's file: it proves what
 * the driver does with these answers, never that a camera works. "fault=<n>" gives a wrong answer on purpose (enum below).
 * What it sees goes to stderr as "fakecam: ...". SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "qemu/osdep.h"
#include "qemu/units.h"
#include "qemu/timer.h"
#include "qemu/module.h"
#include "hw/pci/pci.h"
#include "hw/pci/msi.h"
#include "hw/qdev-properties.h"
#include "qom/object.h"
#include "qapi/error.h"

#define TYPE_FAKECAM "fakecam"
OBJECT_DECLARE_SIMPLE_TYPE(FakeCam, FAKECAM)

enum fault {
    F_NONE,
    F_CHAN_OFFSET,      /* 1  a channel's ring is outside the chip's memory */
    F_CHAN_SOURCE,      /* 2  a channel's interrupt number is 9 */
    F_CHAN_NAME,        /* 3  a channel's name without an end */
    F_CHAN_SIZE,        /* 4  a ring of 2^20 entries, which the memory has room for */
    F_BUF_COUNT,        /* 5  a returned list says that it has 1000 buffers */
    F_BUF_TAG,          /* 6  a returned buffer has a tag the driver never gave */
    F_FREE_BOGUS,       /* 7  the chip frees memory it was never given */
    F_ALLOC_HUGE,       /* 8  the chip asks for more memory than there is */
    F_ALLOC_WRAP,       /* 9  the chip asks for 2^32 - 16 bytes */
    F_IRQ_STUCK,        /* 10 the interrupt can't be cleared, from the fourth picture of a stream on */
    F_STOP_DEAF,        /* 11 no answer to "stop the channel", and the frames go on */
    F_STOP_KEEPS,       /* 12 "stop" is answered but the buffers never come back */
    F_SENSOR_HUGE,      /* 13 a sensor of 65535 x 65535 */
    F_NO_HEAP,          /* 14 the chip asks for no heap */
    F_NO_WAKE,          /* 15 the chip never wakes up */
    F_ANSWER_FAR,       /* 16 the answer to a command points outside the memory */
    F_START_FAILS,      /* 17 "start the channel" ends with an error */
    F_CHAN_TABLE,       /* 18 the table of channels is outside the memory */
    F_TEXT_FAR,         /* 19 a text message points outside the memory */
    F_DEAF,             /* 20 no answer to any command */
    F_TABLE_LOST,       /* 21 the page table is lost when the clocks are reset */
    F_FREE_TWICE,       /* 22 the chip frees the same memory twice */
    F_FLOOD,            /* 23 from the first frame on, a new text message for each one that is taken */
    F_STOP_REFUSED,     /* 24 "stop the channel" ends with an error, and the frames go on */
    F_LATE_BUFFERS,     /* 25 buffers are not taken for 4 seconds, and then used */
    F_ONCE,             /* 26 it wakes up the first time and never again (a start that fails after sleep) */
    F_HALT_DEAF,        /* 27 it doesn't stop when it is told, and goes on when it is halted, with the addresses it had */
    F_TABLE_BLIND,      /* 28 the page table works, but reads as zeros */
    F_START_STUCK,      /* 29 the interrupt can't be cleared, from the first command on */
    F_START_LATE,       /* 30 no answer to "start the channel", and it starts three seconds later */
    F_RETURN_EARLY,     /* 31 the second stream returns a buffer that it hasn't been given yet, and then doesn't start */
};

enum { IO, DBG, H2T, T2H, SHM, TERM, IOT2H, NCH };
static const struct { const char *name; uint32_t type, source, size; } chans[NCH] = {
    { "IO", 0, 0, 8 }, { "DEBUG", 0, 0, 4 }, { "BUF_H2T", 0, 1, 8 }, { "BUF_T2H", 1, 2, 8 },
    { "SHAREDMALLOC", 1, 3, 4 }, { "TERMINAL", 2, 3, 8 }, { "IO_T2H", 1, 3, 4 },
};
#define QUEUE_SIZE 0x4000
#define RING(c) (s->queue + 0x800 + (c) * 0x400)
#define MEM_SIZE (256 * MiB)
#define TEXT_AT 0x700000            /* inside the 8 MB of the firmware */
#define BUFS 32

struct FakeCam {
    PCIDevice pdev;
    MemoryRegion s2io, s2mem, ispio;
    uint32_t fault;
    uint32_t s2[0x10000 / 4], isp[0x100000 / 4];
    uint32_t status, enable, queue, idx[NCH], shm;
    uint32_t held[BUFS], nheld, w, h, frame, page0, stale;
    uint32_t ticks, refused, floods, wakes, starts, answer, answer_at;
    uint8_t list[0x180];                /* the last list of buffers that was given back */
    bool running, streaming, asked, early, small, deaf, said;
    QEMUTimer *frames, *wake, *storm, *late;
};

#define SAY(...) fprintf(stderr, "fakecam: " __VA_ARGS__)
static uint8_t *mem(FakeCam *s) { return memory_region_get_ram_ptr(&s->s2mem); }
static uint32_t rd(FakeCam *s, uint32_t at) { return at <= MEM_SIZE - 4 ? ldl_le_p(mem(s) + at) : 0; }
static void wr(FakeCam *s, uint32_t at, uint32_t v) { if (at <= MEM_SIZE - 4) stl_le_p(mem(s) + at, v); }

static void irq(FakeCam *s, int c) {
    s->status |= 0x10 << chans[c].source;
    if (s->enable && msi_enabled(&s->pdev)) msi_notify(&s->pdev, 0);
}

/* a message from the chip: an entry is free while bit 0 is set */
static void tell(FakeCam *s, int c, uint32_t addr, uint32_t req, uint32_t resp) {
    uint32_t e = RING(c) + s->idx[c] * 64;
    if (!(rd(s, e) & 1)) { SAY("%s is full\n", chans[c].name); return; }
    s->idx[c] = (s->idx[c] + 1) % chans[c].size;
    wr(s, e + 4, req);
    wr(s, e + 8, resp);
    wr(s, e, addr & ~3u);
    irq(s, c);
}

static void text(FakeCam *s, const char *t) {
    memcpy(mem(s) + TEXT_AT, t, strlen(t) + 1);
    tell(s, TERM, s->fault == F_TEXT_FAR ? 0xfffff000 : TEXT_AT, strlen(t), 0);
}

static void give_back(FakeCam *s) {
    uint32_t at = s->held[0];
    memcpy(s->list, mem(s) + at, sizeof s->list);
    s->nheld--;
    memmove(s->held, s->held + 1, s->nheld * 4);
    if (s->fault == F_BUF_COUNT) wr(s, at + 4, 1000);
    if (s->fault == F_BUF_TAG) { wr(s, at + 40, 0x41414140); wr(s, at + 44, 0x41414141); }
    tell(s, T2H, at, 0x180, 0x10000000);
}

static void doorbell(FakeCam *s, uint32_t v);

/* interrupts before the driver asks for any, and while it reads the table of channels */
static void storm(void *opaque) {
    FakeCam *s = opaque;
    if (s->running) return;
    s->status |= 0x10;
    if (msi_enabled(&s->pdev)) msi_notify(&s->pdev, 0);
    timer_mod_ns(s->storm, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + 20000);
}

/* what an answer to "start the channel" left for later */
static void late(void *opaque) {
    FakeCam *s = opaque;
    if (s->fault == F_START_LATE) { SAY("it started after all: the light is on and nobody told it to stop\n"); s->streaming = true; return; }
    wr(s, s->answer_at + 4, 0x100 | 5 << 16);
    wr(s, s->answer, s->answer_at | 1);
    irq(s, IO);
}
static void after(QEMUTimer *t, int ms) { timer_mod(t, qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL) + ms); }

/* one YUYV picture, through the chip's page table, as the driver set it up when the picture is written */
static void frame(void *opaque) {
    FakeCam *s = opaque;
    if (s->deaf) {                      /* halted, and still writing where it wrote before */
        after(s->frames, 33);
        if (pci_get_word(s->pdev.config + PCI_COMMAND) & PCI_COMMAND_MASTER && !s->said) { SAY("DMA to an address from before it was halted\n"); s->said = true; }
        return;
    }
    if (!s->streaming) return;
    timer_mod(s->frames, qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL) + 33);
    if (s->fault == F_LATE_BUFFERS && ++s->ticks == 120) { SAY("taking the buffers now\n"); doorbell(s, 0x20); }
    if (!s->nheld) return;
    if (!(pci_get_word(s->pdev.config + PCI_COMMAND) & PCI_COMMAND_MASTER)) {
        if (!s->refused++) SAY("a picture was not written: no access to the memory\n");
        return;
    }
    uint32_t addr = rd(s, s->held[0] + 8), at = (addr & 0x3fffffff), left = s->w * s->h * 2, off = 0;
    uint8_t page[4096];
    uint32_t last = 0;
    while (left) {
        uint32_t slot = at >> 12, in = at & 4095, n = MIN(4096 - in, left);
        uint32_t pfn = slot < 4096 ? s->s2[(0x9000 + slot * 4) / 4] : 0;
        for (uint32_t i = 0; i < n; i++) page[i] = (off + i) & 1 ? 128 : (uint8_t)((off + i) / 2 % s->w + s->frame * 4);
        if (!pfn) { if (!s->page0++) SAY("DMA to page 0 (slot %u, %ux%u)\n", slot, s->w, s->h); }
        else if (pfn == last) SAY("DMA to the driver's spare page\n");     /* a slot that is not in use */
        else pci_dma_write(&s->pdev, ((dma_addr_t)pfn << 12) + in, page, n);
        last = pfn; at += n; off += n; left -= n;
    }
    s->frame++;
    if (s->fault == F_IRQ_STUCK && s->frame == 3) SAY("the interrupt is stuck now\n");
    if (s->stale) { SAY("writing frames after it was told to stop\n"); s->stale = 0; }
    give_back(s);
    if (s->fault == F_FLOOD && s->frame == 2) { SAY("flooding\n"); for (int i = 0; i < 8; i++) text(s, "fakecam: more\n"); }
    if (s->fault == F_FREE_BOGUS && s->frame == 2) tell(s, SHM, 0x3000040, 0, 0);
    if (s->fault == F_FREE_TWICE && s->frame == 2) { tell(s, SHM, s->shm, 0, 0); tell(s, SHM, s->shm, 0, 0); s->shm = 0; }
}

static void command(FakeCam *s, uint32_t e) {
    uint32_t at = rd(s, e) & ~3u, d = at + 8;
    uint16_t op = rd(s, at + 4) & 0xffff, status = 0;
    if (s->fault == F_DEAF && op) { SAY("no answer to %#x\n", op); return; }
    switch (op) {
    case 0x000:
        if (!s->shm) tell(s, SHM, 0, s->fault == F_ALLOC_HUGE ? 0x20000000 : s->fault == F_ALLOC_WRAP ? 0xfffffff0 : 0x12340, 0x54455354);
        break;
    case 0x001: if (s->shm) { tell(s, SHM, s->shm, 0, 0); s->shm = 0; } break;
    case 0x004: text(s, "fakecam: hello\n"); break;
    case 0x00a: s->isp[0xc3000 / 4] = 0x8042006; s->running = false; SAY("powered down\n"); return;
    case 0x10d: wr(s, d + 16, s->small ? 5 : 4); wr(s, d + 24, 0x9774); wr(s, d + 88, 1); break;
    case 0x106:
        wr(s, d + 8, s->fault == F_SENSOR_HUGE ? 0xffffffff : s->small ? 848 | 588 << 16 : 1280 | 720 << 16);
        break;
    case 0x111: SAY("calibration file: %u bytes\n", rd(s, d + 8)); break;
    case 0x801: SAY("crop %ux%u at %u,%u\n", rd(s, d + 12), rd(s, d + 16), rd(s, d + 4), rd(s, d + 8)); break;
    case 0xb01: s->w = rd(s, d + 4); s->h = rd(s, d + 8); SAY("output %ux%u\n", s->w, s->h); break;
    case 0x100:
        if (s->fault == F_START_FAILS) { status = 5; break; }
        if (s->fault == F_START_LATE) { after(s->late, 3000); return; }
        if (s->fault == F_RETURN_EARLY && s->starts++ == 1) {
            memcpy(mem(s) + TEXT_AT + 0x1000, s->list, sizeof s->list);
            tell(s, T2H, TEXT_AT + 0x1000, 0x180, 0x10000000);
            s->answer = e; s->answer_at = at; after(s->late, 200);
            return;
        }
        s->streaming = true; s->frame = s->ticks = 0;
        if (s->nheld) SAY("%u buffers came before the start\n", s->nheld);
        tell(s, IOT2H, 0, 0, 0);
        timer_mod(s->frames, qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL) + 33);
        break;
    case 0x101:
        SAY("stop after %u frames, %u writes to page 0, %u refused\n", s->frame, s->page0, s->refused);
        timer_del(s->late);
        if (s->fault == F_STOP_DEAF || s->fault == F_HALT_DEAF) { s->stale = 1; return; }
        if (s->fault == F_STOP_REFUSED) { s->stale = 1; status = 5; break; }
        s->streaming = false;
        break;
    case 0x104: while (s->nheld && s->fault != F_STOP_KEEPS) give_back(s); s->nheld = 0; break;
    }
    wr(s, at + 4, op | (uint32_t)status << 16);
    wr(s, e, (s->fault == F_ANSWER_FAR && op == 0x10d ? 0xffffff00 : at) | 1);
    irq(s, IO);
}

static void doorbell(FakeCam *s, uint32_t v) {
    if (!s->running) return;
    for (int c = 0; c < NCH; c++) {
        if (!(v & (0x10 << chans[c].source))) continue;
        if (c == SHM && s->asked && !s->shm) {          /* the driver's answer to "give me memory" */
            uint32_t a = rd(s, RING(SHM));
            if (a & 1 && a != 1) { s->shm = a & ~3u; s->asked = false; SAY("got memory at %#x\n", s->shm); }
        }
        if (c == TERM && s->fault == F_FLOOD && s->streaming && s->frame >= 2 && rd(s, RING(TERM) + s->idx[TERM] * 64) & 1) {
            if (!(++s->floods % 100000)) SAY("%u messages\n", s->floods);
            text(s, "fakecam: more\n");
        }
        if (chans[c].type) continue;
        if (c == H2T && s->fault == F_LATE_BUFFERS && s->ticks < 120) continue;
        for (;;) {
            uint32_t e = RING(c) + s->idx[c] * 64, a = rd(s, e);
            if (a & 1) break;
            s->idx[c] = (s->idx[c] + 1) % chans[c].size;
            if (c == IO) command(s, e);
            else if (c == H2T) {
                if (s->nheld < BUFS) s->held[s->nheld++] = a & ~3u;
                wr(s, e, a | 1);
                irq(s, H2T);
            } else { wr(s, e, a | 1); irq(s, c); }
        }
    }
}

static void wake(void *opaque) {
    FakeCam *s = opaque;
    if (s->fault == F_NO_WAKE || (s->fault == F_ONCE && s->wakes++)) { SAY("not waking up\n"); return; }
    SAY("firmware starts: %.8s\n", (char *)mem(s));
    uint32_t empty = 0;
    for (int i = 0; i < 4096; i++) empty += !s->s2[(0x9000 + i * 4) / 4];
    if (empty) SAY("DMA to page 0 is one mistake away: %u empty slots\n", empty);
    s->queue = s->shm = s->nheld = 0;
    s->streaming = s->asked = false;
    s->isp[0xc3000 / 4] = NCH;
    s->isp[0xc3004 / 4] = QUEUE_SIZE - 1;
    s->isp[0xc300c / 4] = s->fault == F_NO_HEAP ? 0 : 0x20000;
    s->status |= 0x10;
}

static void table(FakeCam *s) {
    s->queue = s->isp[0xc3004 / 4];
    if (s->queue > MEM_SIZE - QUEUE_SIZE) { SAY("queue at %#x?\n", s->queue); return; }
    for (int c = 0; c < NCH; c++) {
        uint32_t t = s->queue + c * 256, ring = RING(c), size = chans[c].size, source = chans[c].source;
        memset(mem(s) + t, 0, 256);
        strcpy((char *)mem(s) + t, chans[c].name);
        if (c == TERM) {
            if (s->fault == F_CHAN_OFFSET) ring = MEM_SIZE - 64;
            if (s->fault == F_CHAN_SIZE) size = 1 << 20;
            if (s->fault == F_CHAN_SOURCE) source = 9;
            if (s->fault == F_CHAN_NAME) memset(mem(s) + t, 'A', 256);
        }
        if (!(s->fault == F_CHAN_NAME && c == TERM)) wr(s, t + 64, chans[c].type);
        wr(s, t + 68, source); wr(s, t + 72, size); wr(s, t + 76, ring);
        for (uint32_t i = 0; i < chans[c].size; i++) wr(s, RING(c) + i * 64, 1);
        s->idx[c] = 0;
    }
    s->asked = true;
    s->isp[0xc3000 / 4] = s->fault == F_CHAN_TABLE ? 0xfffff000 : s->queue;
    s->status |= 0x10;
}

static uint64_t s2_read(void *o, hwaddr a, unsigned n) {
    FakeCam *s = o;
    /* "is it locked, ready, calibrated?": always yes (the bits are those of the driver's fthd_reg.h) */
    switch (a) {
    case 0x000c: return 1 << 15;
    case 0x2018: return 0;
    case 0x241c: return 1 << 10;
    case 0x2444: return 1 << 13;
    case 0x2810: case 0x28b8: return 1;
    case 0x284c: return 3;
    case 0x2854: return 2;
    }
    if (s->fault == F_TABLE_BLIND && a >= 0x9000 && a < 0xd000) return 0;
    return s->s2[a / 4];
}
static void s2_write(void *o, hwaddr a, uint64_t v, unsigned n) {
    FakeCam *s = o;
    s->s2[a / 4] = v;
    if (s->fault == F_TABLE_LOST && a == 0x14 && !v) memset(&s->s2[0x9000 / 4], 0, 0x4000);      /* the clocks' reset */
}

static uint64_t isp_read(void *o, hwaddr a, unsigned n) {
    FakeCam *s = o;
    return a == 0x41000 ? s->status : s->isp[a / 4];
}
static void isp_write(void *o, hwaddr a, uint64_t v, unsigned n) {
    FakeCam *s = o;
    s->isp[a / 4] = v;
    switch (a) {
    case 0x41024: if (!(s->fault == F_IRQ_STUCK && s->frame > 3) && !(s->fault == F_START_STUCK && s->running)) s->status &= ~v; break;
    case 0x41004: s->enable = v; break;
    case 0x40004:                           /* the chip's processor: runs, or is halted */
        if (v & 1) { timer_mod(s->wake, qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL) + 5); }
        else { timer_del(s->late); s->deaf |= s->fault == F_HALT_DEAF && s->streaming; s->running = s->streaming = false; s->status = s->frame = 0; timer_del(s->storm); }
        break;
    case 0x41020: if (s->running) doorbell(s, v); else if (v & 0x10 && !s->queue && s->isp[0xc301c / 4]) { table(s); if (s->early) storm(s); } break;
    case 0xc300c: if (v == 0x8042006) { s->isp[a / 4] = 0; s->running = true; SAY("running\n"); } break;
    }
}
static const MemoryRegionOps s2_ops = { .read = s2_read, .write = s2_write, .endianness = DEVICE_LITTLE_ENDIAN, .impl = { 4, 4 } };
static const MemoryRegionOps isp_ops = { .read = isp_read, .write = isp_write, .endianness = DEVICE_LITTLE_ENDIAN, .impl = { 4, 4 } };

static void fakecam_reset(DeviceState *d) {
    FakeCam *s = FAKECAM(d);
    SAY("reset\n");
    timer_del(s->frames); timer_del(s->wake); timer_del(s->storm); timer_del(s->late);
    memset(s->s2, 0, sizeof s->s2); memset(s->isp, 0, sizeof s->isp); memset(s->idx, 0, sizeof s->idx);
    s->status = s->enable = s->queue = s->shm = s->nheld = s->frame = s->page0 = s->stale = s->ticks = s->refused = 0;
    s->running = s->streaming = s->asked = s->deaf = s->said = false;
}

static void fakecam_realize(PCIDevice *p, Error **errp) {
    FakeCam *s = FAKECAM(p);
    if (msi_init(p, 0, 1, true, false, errp)) return;
    /* put to sleep and woken up it goes on as it was, though it says that it forgets all: Linux takes that for a reset */
    if (pci_pm_init(p, 0, errp) < 0) return;
    pci_set_word(p->config + p->pm_cap + PCI_PM_PMC, 3); pci_set_word(p->wmask + p->pm_cap + PCI_PM_CTRL, PCI_PM_CTRL_STATE_MASK);
    memory_region_init_io(&s->s2io, OBJECT(s), &s2_ops, s, "fakecam-s2", 0x10000);
    memory_region_init_io(&s->ispio, OBJECT(s), &isp_ops, s, "fakecam-isp", 0x100000);
    if (!memory_region_init_ram(&s->s2mem, OBJECT(s), "fakecam-mem", MEM_SIZE, errp)) return;
    pci_register_bar(p, 0, PCI_BASE_ADDRESS_MEM_TYPE_64, &s->s2io);
    pci_register_bar(p, 2, PCI_BASE_ADDRESS_MEM_TYPE_64 | PCI_BASE_ADDRESS_MEM_PREFETCH, &s->s2mem);
    pci_register_bar(p, 4, PCI_BASE_ADDRESS_MEM_TYPE_64, &s->ispio);
    s->frames = timer_new_ms(QEMU_CLOCK_VIRTUAL, frame, s);
    s->wake = timer_new_ms(QEMU_CLOCK_VIRTUAL, wake, s);
    s->storm = timer_new_ns(QEMU_CLOCK_VIRTUAL, storm, s);
    s->late = timer_new_ms(QEMU_CLOCK_VIRTUAL, late, s);
}

static const Property props[] = { DEFINE_PROP_UINT32("fault", FakeCam, fault, 0), DEFINE_PROP_BOOL("early", FakeCam, early, false),
                                  DEFINE_PROP_BOOL("small", FakeCam, small, false) };

static void fakecam_class(ObjectClass *c, void *data) {
    DeviceClass *dc = DEVICE_CLASS(c);
    PCIDeviceClass *k = PCI_DEVICE_CLASS(c);
    k->realize = fakecam_realize;
    k->vendor_id = 0x14e4; k->device_id = 0x1570; k->class_id = PCI_CLASS_MULTIMEDIA_OTHER;
    device_class_set_legacy_reset(dc, fakecam_reset);
    device_class_set_props(dc, props);
}
static const TypeInfo info = {
    .name = TYPE_FAKECAM, .parent = TYPE_PCI_DEVICE, .instance_size = sizeof(FakeCam), .class_init = fakecam_class,
    .interfaces = (InterfaceInfo[]) { { INTERFACE_CONVENTIONAL_PCI_DEVICE }, { } },
};
static void fakecam_types(void) { type_register_static(&info); }
type_init(fakecam_types)
