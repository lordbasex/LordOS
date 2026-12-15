#!/bin/sh
# wlfds_headless.sh [mode ...] — one client must not take lord-server's open files (src/wl/wlfds.h;
# tests/wlfds_client.c, build/wlfds-client). A headless lord-server of its own on the CPU path, in a private runtime
# folder and home, started with a limit of WLFDS_LIMIT open files (4096: the table can be filled in a moment, on any
# machine; lord-server's bounds are the same at 65536). For every mode a client floods and never reads, and then,
# with that client still connected if lord-server let it be, a second one opens a window:
#   park sync              files no request takes: closed at the bound (a sixteenth of the limit), the log says so
#   dmabuf                 parameter sets with a plane each: refused at a quarter of the limit
#   keymap feedback selection   files lord-server sends that are never read: closed (by the files or by the bytes)
#   pools                  shm pools: lord-server keeps no file of them, but a mapping of each: closed at an eighth
#                          of the mappings a process may have, the log says so
#   poolcrowd              connections that each stay under that, more than half of the mappings together: the one
#                          with the most is closed, a window opens with the others still there, and after they
#                          leave nothing stays mapped or counted (a second round ends as the first)
#   burst                  three quarters of the bound in shm pools, sent at once to a stopped lord-server (SIGSTOP and
#                          SIGCONT, only to the server started here): an app that is not flooding stays
#   crowd                  connections that each stay under the bound, more than the limit together: the last sixteenth
#                          of the limit stays lord-server's own, and a window opens once they have left
#   writers                an app's paste waits to be read while another app with the keyboard sets selections it
#                          never answers and pastes into pipes it never reads: the first paste still comes whole
#   ctrunc                 connections that send more files in one message than libwayland has room for (253, the
#                          kernel says MSG_CTRUNC): only the 28 that fit reach lord-server, none stays once they go
# and in none of them lord-server's open files go up by more than the bound and a little, the window opens, and
# lord-server goes on. No clock: a flood ends when its connection is gone, or at a count past the limit.
# Run from server/ (tests/run_suites.sh does). Exit 77 when something it needs is missing, 1 on a failure.
# WLFDS_DEBUG=1 shows lord-server's log; WLFDS_SERVER and WLFDS_CLIENT replace the binaries.
cd "$(dirname "$0")/.." || exit 1
THEME=../themes/default/theme.bundle.js
CLIENT=${WLFDS_CLIENT:-build/wlfds-client}
SERVER=${WLFDS_SERVER:-build/lord-server}
LIMIT=${WLFDS_LIMIT:-4096}
[ -x "$SERVER" ] && [ -x "$CLIENT" ] && [ -f "$THEME" ] || { echo "needs $SERVER, $CLIENT and $THEME"; exit 77; }
PART=$(sed -n 's/^#define WLFDS_PART \([0-9]*\) .*/\1/p' src/wl/wlfds.h)
PENDING=$(sed -n 's/^#define WLFDS_PENDING_MAX \([0-9]*\) .*/\1/p' src/wl/wlfds.h)
RESERVE=$(sed -n 's/^#define WLFDS_RESERVE_MAX \([0-9]*\) .*/\1/p' src/wl/wlfds.h)
DPART=$(sed -n 's/^#define WLFDS_DMABUF_PART \([0-9]*\) .*/\1/p' src/wl/wlfds.h)
SHM=$(sed -n 's/^#define WLFDS_SHM_MAX \([0-9]*\) .*/\1/p' src/wl/wlfds.h)
DMABUFS=$(sed -n 's/^#define WLFDS_DMABUF_MAX \([0-9]*\) .*/\1/p' src/wl/wlfds.h)
[ -n "$PART" ] && [ -n "$PENDING" ] && [ -n "$RESERVE" ] && [ -n "$DPART" ] && [ -n "$DMABUFS" ] && [ -n "$SHM" ] || { echo "src/wl/wlfds.h has not the bounds this test reads"; exit 1; }
[ $((LIMIT / PART)) -lt "$PENDING" ] && PENDING=$((LIMIT / PART))       # wlfds_pending()
[ $((LIMIT / PART)) -lt "$RESERVE" ] && RESERVE=$((LIMIT / PART))       # wlfds_ceiling()
[ $((LIMIT / DPART)) -lt "$DMABUFS" ] && DMABUFS=$((LIMIT / DPART))     # wlfds_dmabufs()
MAPS=$(cat /proc/sys/vm/max_map_count 2>/dev/null)
[ -n "$MAPS" ] && [ "$MAPS" -ge 1024 ] || MAPS=65530
SPART=$(sed -n 's/^#define WLFDS_SHM_PART \([0-9]*\) .*/\1/p' src/wl/wlfds.h)
APART=$(sed -n 's/^#define WLFDS_SHM_ALL_PART \([0-9]*\) .*/\1/p' src/wl/wlfds.h)
[ -n "$SPART" ] && [ -n "$APART" ] || { echo "src/wl/wlfds.h has not the bounds this test reads"; exit 1; }
[ $((MAPS / SPART)) -lt "$SHM" ] && SHM=$((MAPS / SPART))               # wlfds_shm()
SHMALL=$((MAPS / APART))                                                # wlfds_shm_all()
D=$(mktemp -d "${TMPDIR:-/tmp}/lfd.XXXXXX") || exit 1
P=''
trap '[ -n "$P" ] && { kill -CONT $P 2>/dev/null; kill $P 2>/dev/null; }; rm -rf "$D"' EXIT
mkdir -p "$D/home/.config/lordos"
chmod 700 "$D"
echo '{"schema": 9, "desktopChosen": true, "welcomeShown": true, "language": "en"}' >"$D/home/.config/lordos/settings.json"
# the limit is the hard one too: lord-server raises its soft limit as far as the hard one lets it (nofile.c)
( ulimit -n "$LIMIT" || exit 77
  exec env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
      XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LORD_HEADLESS_DRAW=1 \
      "$SERVER" --headless 1280x800 --theme "$THEME" --timeout 3600 >"$D/server.log" 2>&1 ) &
P=$!
i=0 S=''
while [ $i -lt 120 ] && [ -z "$S" ]; do
    sleep 0.25
    S=$(ls "$D" 2>/dev/null | grep '^wayland-[0-9]*$' | head -1)
    i=$((i + 1))
done
[ -n "$S" ] || { echo "lord-server made no Wayland socket"; tail -20 "$D/server.log"; exit 1; }
sleep 2                                     # the theme is up (the trap ends lord-server, not its --timeout)
grep -q "Max open files  *$LIMIT " /proc/$P/limits 2>/dev/null || { echo "lord-server's limit of open files is not $LIMIT"; exit 77; }
LOGS="$D/server.log $D/home/.cache/lordos/compositor.log"
R=0
[ $# -gt 0 ] || set -- park sync dmabuf keymap feedback selection pools burst crowd poolcrowd writers ctrunc
for MODE in "$@"; do
    BEFORE=$(cat $LOGS 2>/dev/null | grep -c "wayland: client disconnected")
    N=$((LIMIT * 3))
    EACH=''
    [ "$MODE" = burst ] && N=$((PENDING * 3 / 4))
    [ "$MODE" = writers ] && N=40
    [ "$MODE" = ctrunc ] && N=32
    [ "$MODE" = pools ] && N=$((SHM * 2))
    [ "$MODE" = crowd ] && { EACH=$((PENDING - 28)); N=$((LIMIT / EACH + 4)); }
    [ "$MODE" = poolcrowd ] && { EACH=$((SHM - 64)); N=$((SHMALL / EACH + 2)); }
    # (a host with vm.max_map_count raised: half of it in pools, twice, is a long test)
    [ "$MODE" = poolcrowd ] && [ "$SHMALL" -gt 65536 ] && { echo "skip poolcrowd: vm.max_map_count is $MAPS here"; continue; }
    XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY="$S" "$CLIENT" "$MODE" $P $N $EACH >"$D/client.out" 2>"$D/client.err"
    C=$?
    kill -CONT $P 2>/dev/null
    if [ "$MODE" = poolcrowd ]; then
        [ $C -eq 77 ] && { echo "skip poolcrowd: lord-server's mappings can't be counted here"; continue; }
        set -- $(sed -n 's/^held //p' "$D/client.out") x x; H1=$1 H2=$2
        set -- $(sed -n 's/^maps //p' "$D/client.out") x x x; MOST=$1 A1=$2 A2=$3
        WINDOW=$(sed -n 's/^window //p' "$D/client.out")
        BAD=''
        [ "$H1" -ge 1 ] 2>/dev/null && [ "$H1" -lt $N ] || BAD="$BAD; $H1 of $N connections stayed (some must, not all: $N x $EACH pools are more than the $SHMALL of all clients)"
        [ "$H1" = "$H2" ] || BAD="$BAD; $H2 connections stayed the second time, $H1 the first: something of the first round is still counted"
        [ "$MOST" -le $((SHMALL + 512)) ] 2>/dev/null || BAD="$BAD; lord-server had $MOST more mappings (at most $SHMALL and a little)"
        [ "$A1" -le 512 ] 2>/dev/null && [ "$A2" -le 512 ] 2>/dev/null || BAD="$BAD; $A1 and $A2 mappings were left after the crowd had gone"
        [ "$WINDOW" = 1 ] || BAD="$BAD; no window opens beside the crowd"
        cat $LOGS 2>/dev/null | grep -q "too many shm pools in all" || BAD="$BAD; lord-server's log does not say \"too many shm pools in all\""
        kill -0 $P 2>/dev/null || BAD="$BAD; lord-server is gone"
        if [ -z "$BAD" ]; then echo "ok   poolcrowd: $N connections of $EACH pools, $H1 stay each time; lord-server's mappings up by $MOST at most, by $A1 and $A2 after they left; a window opens beside them"
        else echo "FAIL poolcrowd${BAD#;}"; cat "$D/client.out" "$D/client.err"; R=1; fi
        kill -0 $P 2>/dev/null || break
        continue
    fi
    if [ "$MODE" = crowd ]; then
        TOP=$(sed -n 's/^top //p' "$D/client.out")
        WINDOW=$(sed -n 's/^window //p' "$D/client.out")
        BAD=''
        [ -n "$TOP" ] && [ "$TOP" -le $((LIMIT - RESERVE + 64)) ] || BAD="$BAD; lord-server had ${TOP:-?} files open (its last $RESERVE of $LIMIT are not for clients)"
        # (the connection that reaches the reserve loses all its files, so the most is up to one connection short of it)
        [ "$TOP" -ge $((LIMIT - RESERVE - EACH - 64)) ] 2>/dev/null || BAD="$BAD; the crowd did not reach the reserve (${TOP:-?} files open)"
        [ "$WINDOW" = 1 ] || BAD="$BAD; no window opens after the crowd left"
        kill -0 $P 2>/dev/null || BAD="$BAD; lord-server is gone"
        if [ -z "$BAD" ]; then echo "ok   crowd: $(sed -n 's/^crowd: //p' "$D/client.out"); lord-server had $TOP files open at most of $LIMIT, a window opens after"
        else echo "FAIL crowd${BAD#;}"; cat "$D/client.out" "$D/client.err"; R=1; fi
        kill -0 $P 2>/dev/null || break
        continue
    fi
    [ $C -eq 77 ] && { echo "skip $MODE: lord-server has no such protocol here"; continue; }
    PEAK=$(sed -n 's/^peak //p' "$D/client.out")
    CLOSED=$(sed -n 's/^closed //p' "$D/client.out")
    WINDOW=$(sed -n 's/^window //p' "$D/client.out")
    SAID=$(cat $LOGS 2>/dev/null | grep "wayland: client disconnected" | tail -n +$((BEFORE + 1)) | head -1)
    WHY=''
    case $MODE in
        park|sync) WANT=1 WHY="too many files sent that no request takes" ;;
        pools) WANT=1 WHY="too many shm pools" ;;
        # (lord-server's files are counted from outside every few requests and these go up and down within one
        # dispatch: the reason in the log is what tells the bound from the 256 KiB of events, which also closes them)
        keymap|feedback|selection) WANT=1 WHY="too many files waiting to be read" ;;
        burst|writers|ctrunc) WANT=0 ;;
        *) WANT=1 ;;
    esac
    BAD=''
    [ "$WINDOW" = 1 ] || BAD="$BAD; a second client could not open a window"
    [ "$CLOSED" = "$WANT" ] || BAD="$BAD; the client was $([ "$CLOSED" = 1 ] && echo closed || echo left connected)"
    MOST=$PENDING
    [ "$MODE" = dmabuf ] && MOST=$DMABUFS
    if [ "$MODE" = ctrunc ]; then
        MOST=$((N * 28))
        ANSWERED=$(sed -n 's/^answered //p' "$D/client.out")
        AFTER=$(sed -n 's/^after //p' "$D/client.out")
        [ "$ANSWERED" = "$N" ] || BAD="$BAD; $ANSWERED of $N connections were answered"
        [ -n "$AFTER" ] && [ "$AFTER" -le 32 ] || BAD="$BAD; lord-server kept ${AFTER:-?} more files after the connections had gone"
    fi
    if [ "$MODE" = writers ]; then
        set -- $(sed -n 's/^paste //p' "$D/client.out") x x; PGOT=$1 PWANT=$2
        grep -q '^focus 1' "$D/client.out" || BAD="$BAD; the apps did not get the keyboard in turn"
        [ "$PGOT" = "$PWANT" ] || BAD="$BAD; the first app's paste came with $PGOT of $PWANT bytes (cut short by the other app's flood)"
        grep -q '^paste .*not the text' "$D/client.out" && BAD="$BAD; the first app's paste is not the text it copied"
    fi
    [ -n "$PEAK" ] && [ "$PEAK" -le $((MOST + 128)) ] || BAD="$BAD; lord-server's open files went up by ${PEAK:-?} (at most $MOST and a little)"
    [ -z "$WHY" ] || echo "$SAID" | grep -q "$WHY" || BAD="$BAD; lord-server's log does not say \"$WHY\""
    kill -0 $P 2>/dev/null || BAD="$BAD; lord-server is gone"
    if [ -z "$BAD" ]; then echo "ok   $MODE: lord-server's open files up by $PEAK at most, client $([ "$CLOSED" = 1 ] && echo closed || echo connected), a window opens${SAID:+ [${SAID#*): }]}"
    else echo "FAIL $MODE${BAD#;}"; cat "$D/client.out" "$D/client.err"; [ -n "$SAID" ] && echo "$SAID"; R=1; fi
    kill -0 $P 2>/dev/null || break
done
[ -n "$WLFDS_DEBUG" ] && tail -40 $LOGS 2>/dev/null
exit $R
