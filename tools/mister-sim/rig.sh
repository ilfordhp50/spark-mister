# Spark - a games-first front end for MiSTer FPGA
# Copyright (C) 2026 Casey (ilfordhp50)
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Helpers for scenarios, sourced inside the rig VM. The SD card is /media/fat,
# the host share /host; screenshots and logs go to /host/out.

OUT=/host/out
SPARK_LOG=/media/fat/spark/spark.log

say() { echo "rig: $*"; }

# Fails the scenario but keeps going, so one run shows every problem.
fail() { echo "FAIL: $*"; echo "$*" >> $OUT/failures; }

start_main() {
    /host/bin/siminput /tmp/simin > $OUT/siminput.log 2>&1 &
    sleep 1
    (cd /media/fat && exec /host/bin/MiSTer > $OUT/main.log 2>&1) &
    wait_core MENU 30
    sleep 3
}

# What the TV shows: the framebuffer, plus the pretend FPGA's state and OSD.
shot() {
    cat /dev/fb0 > $OUT/$1.fb
    cat /dev/shm/sim/state > $OUT/$1.state
    cat /dev/shm/sim/osd > $OUT/$1.osd 2>/dev/null
    say "shot $1: $(tr '\n' ' ' < /dev/shm/sim/state)tty=$(cat /sys/class/tty/tty0/active)"
}

state() { sed -n "s/^$1=//p" /dev/shm/sim/state; }

expect_state() {  # expect_state fb linux
    [ "$(state $1)" = "$2" ] || fail "$1 is '$(state $1)', expected '$2' ($3)"
}

# Input: key N, pad N, hat X Y, down/up key|pad N. Key names for convenience.
press() {
    case "$1" in
        enter) set -- key 28 ;; esc) set -- key 1 ;; f9) set -- key 67 ;; f12) set -- key 88 ;;
        up) set -- key 103 ;; down) set -- key 108 ;; left) set -- key 105 ;; right) set -- key 106 ;;
        a) set -- pad 304 ;; b) set -- pad 305 ;; home) set -- pad 316 ;;
    esac
    echo "$*" > /tmp/simin
    sleep 0.5
}

# Send Main a command. Its FIFO is recreated whenever Main restarts, so never
# block on it.
cmd() { timeout 5 sh -c "echo '$*' > /dev/MiSTer_cmd" || fail "Main didn't take command: $*"; }

wait_core() {  # wait_core NAME [seconds]
    i=0
    while [ "$(cat /tmp/CORENAME 2>/dev/null)" != "$1" ]; do
        [ $i -ge ${2:-60} ] && { fail "core $1 didn't start within ${2:-60}s (is $(cat /tmp/CORENAME 2>/dev/null))"; return 1; }
        sleep 1; i=$((i + 1))
    done
}

wait_log() {  # wait_log PATTERN [seconds]
    i=0
    while ! grep -q "$1" $SPARK_LOG 2>/dev/null; do
        [ $i -ge ${2:-30} ] && { fail "spark.log never said: $1"; return 1; }
        sleep 1; i=$((i + 1))
    done
}

wait_state() {  # wait_state KEY VALUE [seconds]
    i=0
    while [ "$(state $1)" != "$2" ]; do
        [ $i -ge ${3:-30} ] && { fail "$1 never became '$2' (is '$(state $1)')"; return 1; }
        sleep 1; i=$((i + 1))
    done
}

osd() { cat /dev/shm/sim/osd; }

# The OSD line that's selected, without the marker and padding.
osd_selected() { sed -n 's/^[0-9]*=>//p' /dev/shm/sim/osd | sed 's/^ *//; s/ *$//' | head -1; }

# Move down the OSD until the selected line starts with TEXT, then press enter.
osd_pick() {  # osd_pick TEXT [max moves]
    i=0
    while ! osd_selected | grep -q "^$1"; do
        [ $i -ge ${2:-30} ] && { fail "no OSD item '$1' (selected: '$(osd_selected)')"; return 1; }
        press down; i=$((i + 1))
    done
    press enter
    sleep 1
}

osd_title() { sed -n 's/^title=//p' /dev/shm/sim/osd; }

# From wherever MiSTer's menu is, get to its System Settings page.
osd_system() {
    for key in f12 left right f12 left right; do
        osd_title | grep -q "System Settings" && return 0
        press $key; sleep 1
    done
    osd_title | grep -q "System Settings" || fail "couldn't reach System Settings (at '$(osd_title)')"
}
