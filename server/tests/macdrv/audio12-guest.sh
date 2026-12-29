#!/bin/sh
# audio12-guest.sh — what the VM runs (as /data/run.sh) to check lordos-mac-audio12; /data/phase says which part.
# Every line of the result starts with "ok" or "FAIL"; the rest is context. server/tests/macdrv/audio12.sh drives it.
# The referee is the imitation of the chip (fakecs4208/): it keeps the registers and counts every violation.
P=lordos-mac-audio12 M=snd_hda_codec_cs4208_mac
K=$(uname -r)
case $K in 6.12.*) D=snd_hda_codec_cirrus S=6.12 ;; *) D=snd_hda_codec_cs420x S=7.3 ;; esac
PH=$(cat /data/phase)
F=/sys/kernel/debug/fakecs4208
ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; }
is() { d=$1; shift; if "$@" >/dev/null 2>&1; then ok "$d"; else bad "$d"; fi; }
not() { d=$1; shift; if "$@" >/dev/null 2>&1; then bad "$d"; else ok "$d"; fi; }
loaded() { grep -q "^$1 " /proc/modules; }
# what the kernel said before a dclear counts too, at the end
rm -f /tmp/dmesg; said() { cat /tmp/dmesg 2>/dev/null; dmesg; }
dclear() { dmesg -c >> /tmp/dmesg; }
trouble() { said | grep -E 'KASAN|INFO: |inconsistent lock|suspicious RCU|BUG:|Oops|WARNING:|general protection|Call Trace|refcount|use-after|list_(add|del) corruption|UBSAN|hung task|sleeping function|possible circular'; }
kernel_well() {
    if [ -n "$(trouble)" ]; then bad "the kernel complained"; trouble | head; said | grep -B5 -A60 -m1 -E 'BUG:|INFO: |Oops|WARNING:|general protection|UBSAN|refcount|sleeping'; else ok "no oops, no warning"; fi
    # a kernel built with the checks (docs/MAC-DRIVERS.md): lockdep stops at its first report, so it must still be on
    [ ! -e /proc/lockdep_stats ] || is "lockdep and KASAN were on to the end" sh -c 'grep -q "debug_locks: *1" /proc/lockdep_stats && grep -q "^CONFIG_KASAN=y" /boot/config-$(uname -r)'
}
st() { sed -n "s/^$1=//p" $F/state; }
do_() { printf '%s' "$1" > $F/ctl; }
amp() { [ "$(st amp)" = "$1" ]; }
wait_amp() { i=0; while [ $i -lt "$2" ]; do amp "$1" && return 0; sleep 0.2; i=$((i + 1)); done; return 1; }
clean() { v=$(st violations); if [ "$v" = 0 ]; then ok "$1: no violation"; else bad "$1: $v violations, first: $(st first)"; fi; }
spk() { timeout "${2:-30}" aplay -q -d "$1" -D hw:0,1 -f S16_LE -r 44100 -c 4 /dev/zero; }
hp() { timeout 30 aplay -q -d "$1" -D hw:0,0 -f S16_LE -r 48000 -c 2 /dev/zero; }
card_off() { modprobe -r snd_hda_intel; modprobe -r $M; modprobe -r $D; } 2>/dev/null
PCI=$(for d in /sys/bus/pci/devices/*; do grep -q '^0x0403' $d/class && echo $d; done | head -1)
drv() { basename "$(readlink /sys/bus/hdaudio/devices/*/driver)"; }
# as at a start: udev sees the controller, and loads what its rules say
card_on() { udevadm trigger -c add "$PCI"; udevadm settle; i=0; while [ ! -e /sys/bus/hdaudio/devices/*/driver ] && [ $i -lt 40 ]; do sleep 0.2; i=$((i + 1)); done; sleep 1; }
fake() { insmod /data/fakecs4208-$K.ko "$@"; }
nosave() { echo 0 > /sys/module/snd_hda_intel/parameters/power_save; }	# the chip stays awake
save() { echo 1 > /sys/module/snd_hda_intel/parameters/power_save; }
# the kernel tells ALSA about the headphones just after the driver has turned the amplifiers off: up to 2 s for it
jack() { i=0; while [ $i -lt 10 ]; do amixer -c0 cget iface=CARD,name="Headphone Jack" | grep -q ": values=$1" && return 0; sleep 0.2; i=$((i + 1)); done; return 1; }
# the driver's source changed with sed, built in /tmp/c
source_() { rm -rf /tmp/c; cp -r /usr/src/$P-* /tmp/c; cp /tmp/c/kernel-$S/*.h /tmp/c/; }
variant() {
    cp /usr/src/$P-*/cs4208-mac.[ch] /tmp/c/; rm -f /tmp/c/*.ko /tmp/c/*.o
    sed -i "$2" /tmp/c/cs4208-mac.c /tmp/c/cs4208-mac.h
    cat /tmp/c/cs4208-mac.[ch] > /tmp/c/both
    cat /usr/src/$P-*/cs4208-mac.[ch] | cmp -s - /tmp/c/both && bad "$1: nothing was changed"
    make -C /lib/modules/$K/build M=/tmp/c modules > /tmp/o 2>&1 || { grep -A3 error /tmp/o | head; bad "$1: it doesn't build"; }
}
# the clean kernel of a computer that isn't one of these Macs
untainted() { t=$(cat /proc/sys/kernel/tainted); if [ "$t" = 0 ]; then ok "the kernel is untouched (tainted 0) $1"; else bad "the kernel is tainted $1: $t"; fi; }

echo "kernel $K, $(cat /sys/class/dmi/id/sys_vendor) $(cat /sys/class/dmi/id/product_name), $PH"
mount -t debugfs none /sys/kernel/debug 2>/dev/null
sleep 3
case "$PH" in
before | pc | other-before | other)
    untainted "after the start"
    is "the sound card is there" grep -q HDA /proc/asound/cards
    modprobe $D; udevadm trigger -c add; udevadm settle; sleep 2
    not "our module is not loaded" loaded $M
    is "Debian's is" loaded $D
    is "it plays" timeout 20 aplay -q -d 1 -D hw:0,0 -f S16_LE -r 48000 -c 2 /dev/zero
    untainted "after loading everything and playing"
    is "nobody named our module in the log" sh -c '! dmesg | grep -iE "lordos-mac|cs4208.mac"'
    case $PH in other*)
        # another Mac with the same chip: Debian's driver, the same verbs with and without the package
        card_off; fake ssid=0x106b7b00; card_on
        is "a CS4208 of another Mac goes to Debian's driver ($(drv))" [ "$(drv)" = $D ]
        not "ours is still not loaded" loaded $M
        aplay -q -d 1 -D hw:0,0 -f S16_LE -r 48000 -c 2 /dev/zero
        sort $F/log | grep -v -E 'f09|DMA' > /root/verbs-$K-$PH; wc -l < /root/verbs-$K-$PH
        # on 7.3 the comparison is made after the package has been removed
        [ ! -e /root/verbs-$K-other-before ] || [ ! -e /root/verbs-$K-other ] || is "the chip gets the same verbs as without the package" cmp /root/verbs-$K-other-before /root/verbs-$K-other
        ;;
    esac
    [ $PH != before ] || find /lib/modules/$K -name '*.ko*' -exec sha256sum {} + | sort > /root/before
    ;;
install)
    is "the package installs" dpkg -i /data/$P.deb
    is "DKMS built and installed it for $K" sh -c "dkms status -m $P -k $K | grep -q installed"
    not "it is the driver, not the empty module" sh -c "modinfo -F lordos_stub $M | grep -q Y"
    find /lib/modules/$K -name '*.ko*' ! -path '*/updates/*' -exec sha256sum {} + | sort > /root/after
    is "Debian's own modules are untouched" cmp /root/before /root/after
    untainted "after installing"
    ;;
mac9 | mac10)
    # as the package ships: these two Macs' speakers stay off, everything else works
    case $PH in mac9) ID=0x106b6500 ;; mac10) ID=0x106b6600 ;; esac
    is "udev loaded our driver at the start" loaded $M
    card_off; rm -f /var/lib/alsa/asound.state; fake ssid=$ID; dclear; card_on
    is "our driver took the chip ($(drv))" [ "$(drv)" = $M ]
    dmesg | grep lordos; cat /proc/asound/pcm
    is "the log says why the speakers are off" sh -c 'dmesg | grep -q "speakers off: how this model"'
    is "and what the firmware left in the serial port" sh -c 'dmesg | grep -q "serial port 00c4 0baa 0c04 1000 0034"'
    off() {
        is "$1: the amplifiers are off, GPIO0 held low" [ "$(st gpio)" = 1/1/0 -a "$(st raised)" = 0 ]
        is "$1: nothing about the speakers' clocks was written" sh -c "! grep -qE '^0a (706 [1-9a-f]|2 [^0]|72d|70d)' $F/log && ! grep -A1 -E '^24 5 00(00|03|04|05|1f|36)' $F/log | grep -q '^24 4'"
        clean "$1"
    }
    off start
    is "there is no device for them" sh -c '[ ! -e /dev/snd/pcmC0D1p ] && [ $(grep -c playback /proc/asound/pcm) = 1 ]'
    not "and no control" sh -c 'amixer -c0 controls | grep -qE "Internal Speaker|IEC958"'
    do_ clear
    is "the headphones play" hp 2
    is "the microphone records" timeout 20 arecord -q -d 1 -D hw:0,0 -f S16_LE -r 48000 -c 2 /dev/null
    do_ plug; sleep 1; is "headphones in: ALSA says so" jack on
    do_ unplug; sleep 1; is "headphones out: too" jack off
    off playing
    save; hp 1; sleep 4; is "the chip sleeps" [ "$(st afg)" = 3 ]; is "wakes up and plays" hp 1; off "runtime sleep"
    for s in $(cat /sys/power/state); do case $s in mem | freeze)
        do_ clear; do_ forget; echo devices > /sys/power/pm_test; echo $s > /sys/power/state
        is "$s: the chip forgot everything" grep -q FORGOT $F/log
        is "$s: the headphones play again" hp 1; off "$s"
    esac; done
    echo none > /sys/power/pm_test
    card_off; dclear; do_ clear; do_ lose; card_on
    is "a new start after the chip forgot everything, id $(st ssid): ours ($(drv))" [ "$(drv)" = $M ]
    is "the headphones play" hp 1; off "the new start"
    card_off
    ;;
mac8 | mac*-on)
    # mac9-on, mac10-on: these two with their speakers switched on in the source, which nobody has. So that code stays tested
    case $PH in mac8) ID=0x106b6400 MIR=0 ;; mac9-on) ID=0x106b6500 MIR=1 ;; mac10-on) ID=0x106b6600 MIR=1 ;; esac
    case $PH in *-on)
        source_; variant "$PH" 's/\.ssid = 0x106b6[56]00,/& .speakers = true,/'
        card_off; f=$(modinfo -n $M); case $f in *.xz) xz --check=crc32 -k /tmp/c/*.ko; new=/tmp/c/snd-hda-codec-cs4208-mac.ko.xz ;; *) new=/tmp/c/snd-hda-codec-cs4208-mac.ko ;; esac
        is "the changed driver takes the place of the package's until the computer turns off" mount --bind $new $f
        card_on ;;
    esac
    is "udev loaded our driver at the start" loaded $M
    is "QEMU's own sound chip in this Mac is left to its driver ($(drv))" [ "$(drv)" != $M ]
    card_off
    echo "-- a CS4208 of another Mac inside this one"
    fake ssid=0x106b7b00; card_on
    is "it goes to Debian's driver ($(drv))" [ "$(drv)" = $D ]
    card_off; rmmod fakecs4208

    echo "-- start"
    rm -f /var/lib/alsa/asound.state	# a volume that another phase left would come back
    fake ssid=$ID; dclear; card_on
    is "our driver took the chip ($(drv))" [ "$(drv)" = $M ]
    dmesg | grep -E 'lordos|autoconfig|speaker|hp_outs|inputs|Mic' ; cat /proc/asound/pcm
    is "the speakers and the headphones are two devices" sh -c '[ $(grep -c "playback" /proc/asound/pcm) = 2 ]'
    is "amplifiers off after the start, although the firmware left them on" amp 0
    is "and never turned on" [ "$(st raised)" = 0 ]
    is "the volume starts 20 dB under the cap" sh -c 'amixer -c0 cget name="Internal Speaker Playback Volume" | grep -q ": values=40"'
    amixer -c0 cget name="Internal Speaker Playback Volume"
    is "the serial port is set" [ "$(st port)" = "00c4 0baa 0c04 1000 0034" ]
    clean start
    cp $F/log /root/log-$PH-$K-start

    echo "-- playing"
    do_ clear
    is "playing 2 s goes through" spk 2
    echo "the verbs of the speakers' stream, in order:"; grep -vE '^(02|03|04|05|06|07|10|18|19) ' $F/log
    # The exact order: amplifiers off and read back, serial port read back, converter, stream, channel count, read back, on,
    # start; off and read back, stream gone. (Off again when the program closes the device.)
    grep -E '^(0a|1d|24|01 71|01 f15)|AMP|DMA' $F/log | grep -vE '^0a (f00|f05|705|f0c|707)|^1d (f05|705|707|f07)' | grep -vE '^0a (f06 00|a 0000) = 0$' | sed 's/^0a 706 [1-9a-f]0/0a 706 T0/; s/^0a f06 00 = [1-9a-f]0/0a f06 00 = T0/; s/^\(DMA[^ ]*\) .*/\1/; s/^\(AMP[^ ]*\) .*/\1/' > /tmp/got
    cat > /tmp/want <<W
01 715 00 = 0
01 717 01 = 0
01 716 01 = 0
01 715 00 = 0
01 f15 00 = 0
24 5 0000 = 0
24 c 0000 = c4
24 5 0003 = 0
24 c 0000 = baa
24 5 0004 = 0
24 c 0000 = c04
24 5 0005 = 0
24 c 0000 = 1000
24 5 0036 = 0
24 c 0000 = 34
0a 70d 11 = 0
0a 70e 01 = 0
0a 706 T0 = 0
0a 2 4013 = 0
0a 72d 03 = 0
0a f06 00 = T0
0a a 0000 = 4013
0a f2d 00 = 3
AMP-ON
01 715 01 = 0
DMA-START
DMA-STOP
AMP-OFF
01 715 00 = 0
01 717 01 = 0
01 716 01 = 0
01 715 00 = 0
01 f15 00 = 0
0a 706 00 = 0
0a 2 0000 = 0
01 715 00 = 0
01 717 01 = 0
01 716 01 = 0
01 715 00 = 0
01 f15 00 = 0
W
    is "the verbs come in the exact order, channel count last" cmp /tmp/got /tmp/want
    cmp -s /tmp/got /tmp/want || diff /tmp/want /tmp/got | head -60
    is "amplifiers off when it ends" amp 0
    do_ clear; spk 1; spk 1
    is "the channel count is written at every start" [ "$(grep -c '^0a 72d 03' $F/log)" = 2 ]
    clean playing

    echo "-- attacks"
    do_ clear
    /data/attack 0
    not "nothing raised the amplifiers so far" [ "$(st raised)" != 0 ]
    /data/attack 0 play 4 & sleep 2
    is "it plays: amplifiers on" amp 1
    wait
    set -- $(st peak); echo "peaks of the four channels: $*, $(st copies) looks at the buffer, $(st starts) starts"
    is "full scale at full volume reaches the cap, not more" [ "$1" -gt 15000 -a "$1" -le 16384 -a "$2" -le 16384 ]
    if [ $MIR = 1 ]; then is "the second pair repeats left and right" [ "$3" = "$1" -a "$4" = "$2" ]; else is "channels 3 and 4 are silent" [ "$3" = 0 -a "$4" = 0 ]; fi
    clean attacks
    do_ clear
    is "the headphones' device plays" hp 2
    is "its converter lets go of the stream when it ends" [ "$(st hp | cut -d' ' -f1)" = 0 ]
    is "and nothing of it goes to the speakers" [ "$(grep -cE '^0a (706 [1-9a-f]0|2 )' $F/log)" = 0 -a "$(st raised)" = 0 ]

    echo "-- the switch and the headphones"
    do_ clear
    /data/attack 0 play 20 & sleep 2; is "playing: on" amp 1; is "with sound in the buffer ($(st now))" [ "$(st now)" -gt 0 ]
    amixer -q -c0 cset name="Internal Speaker Playback Switch" off; is "switch off: off" amp 0
    sleep 2; is "muted, only silence goes into the buffer, so that it comes back softly ($(st now))" [ "$(st now)" = 0 ]
    amixer -q -c0 cset name="Internal Speaker Playback Switch" on; is "switch on: on" amp 1
    sleep 1; is "and the sound is back ($(st now))" [ "$(st now)" -gt 0 ]
    do_ plug; is "headphones in: off" wait_amp 0 10
    is "ALSA says so" jack on
    do_ unplug; is "headphones out: on" wait_amp 1 10
    if [ $PH = mac10-on ]; then
        # events that this Mac loses while playing
        do_ plug-lost; is "headphones in, no event: off within 2.4 s" wait_amp 0 12
        do_ unplug-lost; is "headphones out, no event: on within 2.4 s" wait_amp 1 12
    fi
    wait; is "it ends: off" amp 0
    n=$(st violations); [ "$n" = 0 ] || echo "with headphones in: $(st first)"
    nosave; spk 1; do_ plug-lost; do_ clear
    is "headphones put in while nothing plays, and the event got lost: a new stream goes through" spk 1
    is "but the amplifiers stay off" [ "$(st raised)" = 0 ]; is "and the desktop is told" jack on
    do_ unplug-lost; spk 1; is "out again, no event: they play" [ "$(st raised)" = 1 ]; is "and it is told" jack off
    clean "a lost event"

    echo "-- errors"
    for e in count coef conv; do
        do_ clear; do_ "break $e"
        not "the chip answers wrong ($e): it doesn't play" spk 1
        is "the amplifiers were never on" [ "$(st raised)" = 0 -a "$(st amp)" = 0 ]
        is "and the converter has no stream" [ "$(st spk | cut -d' ' -f1)" = 0 ]
        do_ mend
    done
    is "it plays again once the chip is well" spk 1
    do_ clear; dclear; do_ "lose-off 3"; spk 1
    is "the \"off\" command gets lost 3 times: off all the same" [ "$(st amp)" = 0 -a "$(grep -c LOST $F/log)" = 3 ]
    is "the log says so" sh -c 'dmesg | grep -q "took 2 tries to turn off"'
    clean "a lost off"
    /data/attack 0 play 3 > /dev/null 2>&1 & sleep 1.5; do_ "lose-off 9999"; wait
    is "it can't be turned off at all: still on" amp 1; do_ clear
    not "then nothing new plays" spk 1
    not "and nothing of the converter or the clocks is written" grep -qE '^0a (706|2|70d|70e|72d) |^24 4 ' $F/log
    do_ mend; is "once it obeys, it plays" spk 1; is "and goes off" amp 0; clean "after that"; save
    do_ clear; /data/attack 0 play 20 & A=$!; sleep 2; kill -9 $A; wait $A 2>/dev/null; sleep 0.5
    is "a player killed in the middle: off, no stream" [ "$(st amp)" = 0 -a "$(st spk | cut -d' ' -f1)" = 0 ]
    clean errors

    echo "-- sleep"
    do_ clear
    echo 1 > /sys/module/snd_hda_intel/parameters/power_save; spk 1; sleep 4
    is "the chip sleeps when nothing plays" [ "$(st afg)" = 3 ]; is "off" amp 0
    is "it wakes up and plays" spk 1
    clean "runtime sleep"
    for s in $(cat /sys/power/state); do case $s in mem | freeze)
        sync	# going to sleep waits for the disk: on a busy computer the player would be over by then, and an idle chip stays asleep
        do_ clear; do_ forget
        /data/attack 0 play 20 > /tmp/a 2>&1 & A=$!; sleep 2; is "$s: playing" wait_amp 1 25
        echo devices > /sys/power/pm_test; echo $s > /sys/power/state
        is "$s: it was still playing" kill -0 $A
        is "$s: the chip forgot everything, its id too" grep -q FORGOT $F/log
        is "$s: the serial port is set again" [ "$(st port)" = "00c4 0baa 0c04 1000 0034" ]
        wait $A; r=$?; cat /tmp/a
        is "$s: the player goes on" [ $r = 0 ]
        # off before the stream was taken away, and nothing on before everything was set again
        awk '/AMP-OFF/ { off = 1 } /AMP-ON/ { off = 0 } /^0a 706 00/ && !off { bad = 1 } /FORGOT/ { if (!off) bad = 1; f = 1 } /^0a 72d 03/ { c = f } /AMP-ON/ && f && !c { bad = 1 } END { exit bad || !f }' $F/log && ok "$s: off before the stream goes, on after everything is back" || bad "$s: wrong order"
        is "$s: off at the end" amp 0
        clean "$s"
    esac; done
    echo none > /sys/power/pm_test

    echo "-- taking the driver away while it plays"
    do_ clear; H=$(basename /sys/bus/hdaudio/devices/*)
    /data/attack 0 play 10 2>&1 & sleep 2; is "playing" wait_amp 1 25
    echo $H > /sys/bus/hdaudio/drivers/$M/unbind; is "unbound: off" amp 0
    wait; is "still off" amp 0
    clean unbind
    card_off; is "our module is out" sh -c "! grep -q '^$M ' /proc/modules"
    echo "-- a new start after the chip forgot everything with no driver there"
    dclear; do_ clear; do_ lose; card_on
    is "our driver took it again, id $(st ssid) ($(drv))" [ "$(drv)" = $M ]
    if [ $PH = mac10-on ]; then
        is "its speakers stay off: nobody knows this Mac's values" sh -c 'dmesg | grep -q "stay off until a restart"'
        is "there is no device for them" [ ! -e /dev/snd/pcmC0D1p ]
        is "the headphones play" hp 1; is "off" amp 0
    else
        [ $PH = mac8 ] || is "the log says what was not as it should" sh -c 'dmesg | grep -q "coefficient 0x04 is 0x9f9f, 0x0c04 is what this Mac needs"'
        is "the serial port is set" [ "$(st port)" = "00c4 0baa 0c04 1000 0034" ]
        is "it plays" spk 1
    fi
    clean "a new start"; card_off; rmmod fakecs4208
    fake ssid=$ID firmware=0; card_on
    is "a chip the firmware never set up: ours ($(drv)), off" [ "$(drv)" = $M -a "$(st amp)" = 0 ]
    clean "no firmware"; card_off; rmmod fakecs4208

    echo "-- again and again"
    fake ssid=$ID; n=0
    for i in 1 2 3 4 5 6 7 8 9 10 11 12; do
        card_on; spk 5 > /dev/null 2>&1 & sleep 0.6; do_ plug; do_ unplug
        [ $((i % 2)) = 0 ] && echo "$(basename $PCI)" > /sys/bus/pci/drivers/snd_hda_intel/unbind
        [ $((i % 2)) = 1 ] && for x in /sys/bus/hdaudio/drivers/$M/hdaudio*; do echo "$(basename $x)" > /sys/bus/hdaudio/drivers/$M/unbind; done
        amp 0 || n=$((n + 1)); wait; card_off; loaded $M && n=$((n + 1))
    done
    is "12 times loaded, playing, headphones in and out, and pulled out: always off, always unloaded" [ $n = 0 ]
    clean "again and again"

    echo "-- turning off while it plays"
    card_on; do_ clear; /data/attack 0 play 60 > /dev/null 2>&1 & sleep 2; is "playing" wait_amp 1 25
    ;;
control)
    # does the referee see a bad driver? The same source with one protection taken out each time
    source_
    for m in cut sleep end readback pause jack; do
        case $m in
        cut) x='/cs4208_spk_frame(&spec->dsp/d; /for (i = 0; i < n .* sizeof(frames/d' w="a sample of" ;;
        sleep) x='s/^\t\.suspend = cs_suspend,$//' w="stream changed" ;;	# the core takes the stream away before the chip sleeps
        end) x='/^static int cs_spk_cleanup/,/^}/s/cs_amp_stream(codec, false);//; /^static int cs_spk_close/,/^}/s/cs_amp_stream(codec, false);//' w="stream changed" ;;
        readback) x='/AC_VERB_GET_GPIO_DATA/,/continue;/d' w="stream changed with the amplifiers on" ;;
        pause) x='/if (spec->amp_on)$/d; /usleep_range(2000, 3000);/d' w="us after the amplifiers went off" ;;
        jack) x='/snd_hda_jack_set_dirty_all/d; /snd_hda_jack_poll_all/d' w="with headphones in" ;;
        esac
        variant $m "$x"
        card_off; fake ssid=0x106b6400; modprobe snd_hda_codec_generic; insmod /tmp/c/snd-hda-codec-cs4208-mac.ko
        modprobe snd_hda_intel; sleep 3
        case $m in sleep) save ;; *) nosave ;; esac
        [ $m != jack ] || { spk 1; do_ plug-lost; }
        [ $m != readback ] || do_ "lose-off 2"
        if [ $m = sleep ]; then
            sync; /data/attack 0 play 20 > /dev/null 2>&1 &
            wait_amp 1 25; echo "before it sleeps: amplifiers $(st amp)"; do_ forget; echo devices > /sys/power/pm_test; echo freeze > /sys/power/state
            grep -q FORGOT $F/log || bad "sleep: the computer didn't sleep"
        else /data/attack 0 play 2 > /dev/null 2>&1 & fi
        wait; sleep 1
        echo "$m: $(st violations) violations, first: $(st first)"
        is "without its \"$m\" protection the referee catches it" sh -c "[ $(st violations) -gt 0 ] && sed -n 's/^first=//p' $F/state | grep -q '$w'"
        card_off; rmmod fakecs4208
    done
    ;;
desktop | desktop9)
    # PipeWire and WirePlumber on the driver itself, as a desktop has them
    if [ ! -e /usr/bin/wireplumber ]; then
        i=0; while ! apt-get -qq update 2>/tmp/o && [ $i -lt 5 ]; do sleep 3; i=$((i + 1)); done
        is "PipeWire installs" sh -c 'DEBIAN_FRONTEND=noninteractive apt-get -y install --no-install-recommends pipewire pipewire-bin wireplumber libspa-0.2-modules dbus-daemon dbus-bin > /tmp/o 2>&1' || tail -5 /tmp/o
    fi
    mkdir -p /etc/wireplumber/wireplumber.conf.d /run/t /root/st; chmod 700 /run/t
    # LordOS's own: a new output starts at 80 %
    echo 'wireplumber.settings = { device.routes.default-sink-volume = 0.512 }' > /etc/wireplumber/wireplumber.conf.d/lordos-volume.conf
    echo 'wireplumber.profiles = { main = { support.logind = disabled, hardware.bluetooth = disabled, hardware.video-capture = disabled } }' > /etc/wireplumber/wireplumber.conf.d/test.conf
    case $PH in desktop) ID=0x106b6400 ;; *) ID=0x106b6500 ;; esac
    card_off; rm -f /var/lib/alsa/asound.state; fake ssid=$ID; card_on
    export XDG_RUNTIME_DIR=/run/t XDG_STATE_HOME=/root/st DBUS_SESSION_BUS_ADDRESS=unix:path=/run/t/bus
    rm -rf /root/st/*; dbus-daemon --session --address=$DBUS_SESSION_BUS_ADDRESS --fork
    pipewire > /tmp/pw 2>&1 & sleep 1
    WIREPLUMBER_DEBUG=2 wireplumber > /tmp/wp 2>&1 & sleep 5
    wpctl status | sed -n '/Audio/,/Video/p'; cat /tmp/wp | tail -15
    pw-dump > /tmp/d
    if [ $PH = desktop9 ]; then	# the speakers are off: the rest of the card must not go with them
        has() { pw-dump | grep -q "\"device.profile.name\": \"lordos-macbook12-$1\""; }
        is "no headphones in: the microphone is there" has mic
        not "no speakers" has speakers
        do_ clear; do_ plug; sleep 2
        is "headphones in: they are there" has headphones; is "with the microphone" has mic; not "still no speakers" has speakers
        pw-cat -p /data/s.wav & sleep 1; is "the headphones play through the desktop" sh -c "wpctl status | grep -A8 Sinks | grep -q '\*.*Headphones' && grep -q 'state: RUNNING' /proc/asound/card0/pcm0p/sub0/status"; wait $!
        do_ unplug; sleep 2; is "headphones out: the microphone stays" has mic
        is "the amplifiers stay off" [ "$(st raised)" = 0 ]; clean "the desktop without speakers"
        pkill wireplumber; pkill pipewire
        kernel_well; exit 0
    fi
    is "the desktop sees our card's own outputs" grep -q '"device.profile.name": "lordos-macbook12-speakers"' /tmp/d
    is "the speakers' device is used without mmap" grep -q '"api.alsa.disable-mmap": true' /tmp/d
    is "the filter is there" grep -q '"node.name": "lordos-macbook12-protection"' /tmp/d
    def() { pw-metadata -n default 2>/dev/null | sed -n "s/.*key:'default.audio.sink' value:'{\"name\":\"\([^\"]*\)\"}'.*/\1/p"; }
    echo "default output: $(def)"
    is "the default output is the speakers" sh -c "echo '$(def)' | grep -q lordos-macbook12-speakers"
    amixer -c0 cget name="Internal Speaker Playback Volume"
    is "the first volume is 20 dB under the cap, not LordOS's 80 %" sh -c 'amixer -c0 cget name="Internal Speaker Playback Volume" | grep -qE ": values=(39|40|41)"'
    do_ clear
    pw-cat -p /data/s.wav & sleep 2
    is "playing through the desktop: amplifiers on" amp 1
    pw-link -l | grep -E 'protection|speakers' | head
    is "it goes through the filter" sh -c "pw-link -l | grep -A1 'protection-out:output_FL' | grep -q lordos-macbook12-speakers"
    cat /proc/asound/card0/pcm1p/sub0/hw_params; is "written with read/write, 4 channels at 44.1 kHz" sh -c 'grep -q "access: RW_INTERLEAVED" /proc/asound/card0/pcm1p/sub0/hw_params && grep -q "channels: 4" /proc/asound/card0/pcm1p/sub0/hw_params && grep -q "rate: 44100 " /proc/asound/card0/pcm1p/sub0/hw_params'
    wait $!; set -- $(st peak); echo "peaks at the first volume: $*"
    is "a full-scale square wave arrives 20 dB under the cap, less the limiter" [ "$1" -gt 200 -a "$1" -le 1640 ]
    wpctl set-volume @DEFAULT_AUDIO_SINK@ 1.0; do_ clear; pw-cat -p /data/s.wav; set -- $(st peak); echo "peaks at 100 %: $*"
    is "at 100 % it stays under the cap" [ "$1" -gt 8000 -a "$1" -le 16384 ]
    wpctl set-volume @DEFAULT_AUDIO_SINK@ 1.5; do_ clear; pw-cat -p /data/s.wav; set -- $(st peak); echo "peaks at 150 %: $*"
    is "at 150 % too" [ "$1" -le 16384 ]
    clean "the desktop's sound"
    do_ clear; pw-cat -p /data/s.wav & sleep 1; do_ plug; sleep 2; echo "default output: $(def)"
    is "headphones in: the output changes to them" sh -c "echo '$(def)' | grep -q lordos-macbook12-headphones"; is "amplifiers off" amp 0
    wait $!; do_ unplug; sleep 2
    is "headphones out: back to the speakers" sh -c "echo '$(def)' | grep -q lordos-macbook12-speakers"
    wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.3; sleep 2; v=$(amixer -c0 cget name="Internal Speaker Playback Volume" | grep -o ": values=.*")
    pkill wireplumber; sleep 1; amixer -q -c0 cset name="Internal Speaker Playback Volume" 5
    wireplumber > /tmp/wp 2>&1 & sleep 5
    is "a volume the person chose comes back, not the first one ($v)" [ "$v" != ": values=40" -a "$v" = "$(amixer -c0 cget name="Internal Speaker Playback Volume" | grep -o ": values=.*")" ]
    echo "$v"; pkill wireplumber; pkill pipewire
    # and without our files the driver alone holds the cap
    ;;
recovery | recovery-both)
    # started with what docs/MAC-DRIVERS.md tells to add in the boot menu
    cat /proc/cmdline
    not "our driver was not loaded at the start" loaded $M
    card_off; fake ssid=0x106b6400; card_on
    not "nor when the chip appears" loaded $M
    if [ $PH = recovery ]; then is "Debian's takes it ($(drv))" [ "$(drv)" = $D ]
    else not "nor is Debian's" loaded $D; is "the plain one takes it ($(drv))" [ "$(drv)" = snd_hda_codec_generic ]; fi
    card_off
    ;;
broken)
    # the kernel's private sound interface "changes": the build must refuse it, and the kernel must install all the same
    v=$(dpkg-query -W -f '${Version}' $P)
    dkms remove -m $P -v "$v" --all >/dev/null 2>&1; dkms add -m $P -v "$v" >/dev/null
    sed -i.bak 's/^0x[0-9a-f]*\(\tsnd_hda_gen_spec_init\t\)/0x00000001\1/' /usr/src/linux-headers-$K/Module.symvers
    for p in linux-image-$K linux-headers-$K; do
        dpkg-reconfigure -fnoninteractive $p > /tmp/o 2>&1; r=$?; tail -5 /tmp/o
        is "$p configures (exit $r)" [ $r = 0 ]
    done
    is "the build was tried and refused" grep -q "private sound interface changed" /var/lib/dkms/$P/$v/$K/x86_64/log/make.log
    is "dpkg has nothing half done" sh -c '[ -z "$(dpkg --audit)" ]'
    is "an empty module took its place" sh -c "modinfo -F lordos_stub $M | grep -q Y"
    not "it doesn't load" modprobe $M
    is "Debian's driver loads" modprobe $D
    mv /usr/src/linux-headers-$K/Module.symvers.bak /usr/src/linux-headers-$K/Module.symvers
    is "with the right headers it builds again" sh -c "dkms remove -m $P -v $v --all; dpkg-reconfigure -fnoninteractive $P; dkms status -m $P -k $K | grep -q installed && ! modinfo -F lordos_stub $M | grep -q Y"
    ;;
newkernel)
    echo "deb http://deb.debian.org/debian trixie-backports main" > /etc/apt/sources.list.d/bpo.list
    i=0; while ! apt-get -qq update 2>/tmp/o && [ $i -lt 5 ]; do sleep 3; i=$((i + 1)); done
    is "a newer kernel and its headers install" sh -c 'DEBIAN_FRONTEND=noninteractive apt-get -y -t trixie-backports install /data/kernel/*.deb > /tmp/o 2>&1'
    tail -8 /tmp/o; dkms status
    is "DKMS built it for the new kernel" sh -c "dkms status -m $P | grep -q '7\.3\..*installed'"
    not "it is the driver, not the empty module" sh -c "modinfo -k \$(ls /lib/modules | grep ^7.3) -F lordos_stub $M | grep -q Y"
    ;;
remove)
    is "the package is removed" dpkg -P $P
    is "DKMS has nothing of it" sh -c "! dkms status | grep -q $P"
    not "no module is left" sh -c "find /lib/modules -name '*cs4208-mac*' | grep -q ."
    not "no file is left" sh -c "find /usr /etc /var/lib/dkms -iname '*mac-audio12*' -o -iname '*macbook12*' | grep -v /var/lib/dpkg | grep -q ."
    find /lib/modules/$K -name '*.ko*' ! -path '*/updates/*' -exec sha256sum {} + | sort > /root/after
    is "Debian's modules are as they were" cmp /root/before /root/after
    is "Debian's driver loads alone" modprobe $D
    not "ours doesn't exist" modprobe $M
    ;;
esac
kernel_well
case $PH in mac8 | mac*-on) amp 1 && ok "the amplifiers are on when the computer turns off"; echo VM-END; sync; echo 5 > /proc/sys/kernel/printk; poweroff -ff ;; esac
