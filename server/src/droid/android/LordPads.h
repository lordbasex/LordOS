/*
 * LordOS's game controllers for Android's EventHub (LordOS docs/ANDROID-CONTROLLERS.md).
 *
 * The container has no input device. lord-server reads the controllers and says, over /run/pads/sock (padproto.h), what they
 * do while an Android window is in front. This class is Android's end: it checks every message and gives EventHub, for each
 * controller, a socket of struct input_event to read, as the Wayland pipes next to it are. Everything is called with EventHub's lock held,
 * and nothing here waits. It uses only libc, so LordOS tests it against lord-server's own end (server/tests/lordpads_test.cpp).
 *
 * Every frame is checked against its controller's description before anything is written: EventHub ends system_server on an
 * event a device didn't declare.
 */
#pragma once

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <sys/un.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "padproto.h"

namespace android {

class LordPads {
public:
    struct Change {
        int slot;
        bool here;
    };

    explicit LordPads(const char* socketPath = "/run/pads/sock") : mPath(socketPath) {}
    ~LordPads() {
        dropAll(nullptr);
        if (mTimer >= 0) ::close(mTimer);
    }
    LordPads(const LordPads&) = delete;
    LordPads& operator=(const LordPads&) = delete;

    int linkFd() const { return mLink; }
    // Readable when it is time to call connect() again; -1 where LordOS has no controllers for Android.
    int timerFd() const { return mTimer; }

    // The start: false when this LordOS has no such socket (an older one), and then nothing is ever tried again.
    bool start() {
        mTimer = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
        if (mTimer < 0) return false;
        if (connect() || errno != ENOENT) return true;
        ::close(mTimer);
        mTimer = -1;
        return false;
    }

    // True when the link is up (linkFd). Otherwise the timer is set for another try.
    bool connect() {
        uint64_t ticks;
        while (mTimer >= 0 && ::read(mTimer, &ticks, sizeof(ticks)) > 0) {
        }
        if (mLink >= 0) return true;
        struct sockaddr_un a = {};
        a.sun_family = AF_UNIX;
        if (mPath.size() >= sizeof(a.sun_path)) return false;
        memcpy(a.sun_path, mPath.c_str(), mPath.size() + 1);
        int fd = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd >= 0 && ::connect(fd, reinterpret_cast<struct sockaddr*>(&a), sizeof(a)) == 0) {
            mLink = fd;
            mHello = false;
            return true;
        }
        int e = errno;
        if (fd >= 0) ::close(fd);
        again();
        errno = e;
        return false;
    }

    // The link is readable: the controllers that came or went are added to changes, and what the others did is there to read.
    // False when the link ended: every controller that was here is in changes as gone.
    bool read(std::vector<Change>* changes) {
        unsigned char b[sizeof(PadFrame) + 1];
        for (int i = 0; i < 64; i++) {
            ssize_t n = ::recv(mLink, b, sizeof(b), MSG_DONTWAIT);
            if (n < 0 && (errno == EAGAIN || errno == EINTR)) return true;
            if (n <= 0 || !take(b, static_cast<size_t>(n), changes)) {
                dropAll(changes);
                again();
                return false;
            }
        }
        return true;
    }

    static std::string path(int slot) { return "/run/pads/" + std::to_string(slot + 1); }
    int slotOf(const std::string& devicePath) const {
        for (int i = 0; i < PAD_MAX; i++) {
            if (mPad[i].here && devicePath == path(i)) return i;
        }
        return -1;
    }
    bool here(int slot) const { return slot >= 0 && slot < PAD_MAX && mPad[slot].here; }
    const PadAdd& description(int slot) const { return mPad[slot].d; }

    // A made-up serial that is the same every time: the first controller of a model is always "lordos-pad-1", so a game keeps
    // the buttons the person chose for it.
    std::string uniqueId(int slot) const {
        int nth = 1;
        for (int i = 0; i < slot; i++) {
            nth += mPad[i].here && mPad[i].d.vendor == mPad[slot].d.vendor && mPad[i].d.product == mPad[slot].d.product;
        }
        return "lordos-pad-" + std::to_string(nth);
    }

    // What EventHub reads the controller from, the caller's to close; its first report is how the controller is now. Opening again
    // ends the one before.
    int open(int slot) {
        int p[2];
        if (!here(slot) || ::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, p)) return -1;
        Pad& pad = mPad[slot];
        if (pad.wr >= 0) ::close(pad.wr);
        pad.wr = p[1];
        PadFrame f = {};
        for (int i = 0; i < PAD_KEYS; i++) {
            if (pad_bit(pad.keys, i)) f.c[f.n++] = {EV_KEY, static_cast<uint8_t>(i), 0, 1};
        }
        for (int i = 0; i < PAD_AXES; i++) {
            if ((pad.d.axes >> i & 1) && pad.axis[i] != pad_neutral(&pad.d, i)) f.c[f.n++] = {EV_ABS, static_cast<uint8_t>(i), 0, pad.axis[i]};
        }
        if (f.n) {
            struct timespec t;
            clock_gettime(CLOCK_MONOTONIC, &t);
            f.time_us = static_cast<uint64_t>(t.tv_sec) * 1000000 + static_cast<uint64_t>(t.tv_nsec) / 1000;
            pass(pad, f);
        }
        return p[0];
    }

    // At most PAD_RUMBLE_MS_MAX at a time; 0 ms stops. LordOS never answers, so a game is never kept waiting.
    void rumble(int slot, uint16_t strong, uint16_t weak, int64_t ms) {
        if (!here(slot) || !mPad[slot].d.rumble || mLink < 0) return;
        PadRumble r = {PAD_RUMBLE, static_cast<uint8_t>(slot), strong, weak,
                       static_cast<uint16_t>(ms < 0 ? 0 : ms > PAD_RUMBLE_MS_MAX ? PAD_RUMBLE_MS_MAX : ms)};
        (void)::send(mLink, &r, sizeof(r), MSG_DONTWAIT | MSG_NOSIGNAL);
    }

private:
    struct Pad {
        bool here = false;
        PadAdd d = {};
        int wr = -1;
        uint8_t keys[PAD_KEY_BYTES] = {};
        int32_t axis[PAD_AXES] = {};
    };

    void again() {
        struct itimerspec t = {};
        t.it_value.tv_sec = 1;
        if (mTimer >= 0) timerfd_settime(mTimer, 0, &t, nullptr);
    }

    void drop(int slot, std::vector<Change>* changes) {
        Pad& pad = mPad[slot];
        if (!pad.here) return;
        if (pad.wr >= 0) ::close(pad.wr);
        pad = Pad();
        if (changes) changes->push_back({slot, false});
    }
    void dropAll(std::vector<Change>* changes) {
        for (int i = 0; i < PAD_MAX; i++) drop(i, changes);
        if (mLink >= 0) ::close(mLink);
        mLink = -1;
    }

    // False: not a message LordOS sends; the link is ended and begun again.
    bool take(const unsigned char* b, size_t n, std::vector<Change>* changes) {
        if (!mHello) return mHello = pad_hello_ok(b, n);
        PadAdd d;
        PadFrame f;
        int slot;
        if (pad_add_ok(b, n, &d)) {
            drop(d.slot, changes);
            Pad& pad = mPad[d.slot];
            pad.here = true;
            pad.d = d;
            for (int i = 0; i < PAD_AXES; i++) pad.axis[i] = pad_neutral(&d, i);
            changes->push_back({d.slot, true});
            return true;
        }
        if (pad_gone_ok(b, n, &slot)) {
            drop(slot, changes);
            return true;
        }
        if (n < 2 || b[1] >= PAD_MAX || !mPad[b[1]].here || !pad_frame_ok(b, n, &mPad[b[1]].d, &f)) return false;
        Pad& pad = mPad[f.slot];
        for (int i = 0; i < f.n; i++) {
            const PadChange& c = f.c[i];
            uint8_t bit = static_cast<uint8_t>(1u << (c.index % 8));
            if (c.kind == EV_ABS) {
                pad.axis[c.index] = c.value;
            } else if (c.value) {
                pad.keys[c.index / 8] |= bit;
            } else {
                pad.keys[c.index / 8] &= static_cast<uint8_t>(~bit);
            }
        }
        // It can't fill while EventHub reads it (this same thread does); if it does, everything starts again.
        return pad.wr < 0 || pass(pad, f);
    }

    static bool pass(Pad& pad, const PadFrame& f) {
        struct input_event ev[PAD_FRAME_MAX + 1] = {};
        for (int i = 0; i <= f.n; i++) {
            ev[i].input_event_sec = static_cast<decltype(ev[i].input_event_sec)>(f.time_us / 1000000);
            ev[i].input_event_usec = static_cast<decltype(ev[i].input_event_usec)>(f.time_us % 1000000);
            if (i == f.n) {
                ev[i].type = EV_SYN;
                ev[i].code = SYN_REPORT;
                break;
            }
            ev[i].type = f.c[i].kind;
            ev[i].code = static_cast<uint16_t>(f.c[i].kind == EV_KEY ? pad_key_code(f.c[i].index) : pad_axis_code(f.c[i].index));
            ev[i].value = f.c[i].value;
        }
        // One packet: whole or not at all.
        ssize_t n = static_cast<ssize_t>(sizeof(ev[0])) * (f.n + 1);
        if (::send(pad.wr, ev, static_cast<size_t>(n), MSG_DONTWAIT | MSG_NOSIGNAL) == n) return true;
        if (errno != EPIPE && errno != ECONNRESET) return false;
        // Android closed (disabled) the device: LordOS goes on, and the state is kept for when it is opened again.
        ::close(pad.wr);
        pad.wr = -1;
        return true;
    }

    std::string mPath;
    int mLink = -1;
    int mTimer = -1;
    bool mHello = false;
    Pad mPad[PAD_MAX];
};

} // namespace android
