#!/bin/sh
# Starts Spark at boot. Called from /media/fat/linux/user-startup.sh
# (Scripts/spark_autostart.sh adds that line).
SPARK_DIR=/media/fat/spark

# Safe mode: with this file on the card, Spark stays out of the way.
[ -e "$SPARK_DIR/safe_mode" ] && exit 0
[ -x "$SPARK_DIR/spark" ] || exit 0

# The log is on the SD card so it can be read on a PC; the previous one is kept.
LOG="$SPARK_DIR/spark.log"
[ -f "$LOG" ] && mv -f "$LOG" "$LOG.old"

(
    "$SPARK_DIR/spark" >"$LOG" 2>&1
    status=$?
    if [ $status -ne 0 ]; then
        echo "spark_boot: Spark exited with $status, handing the screen back to MiSTer" >>"$LOG"
        # Never leave the player on a frozen Spark screen.
        "$SPARK_DIR/spark" --release >>"$LOG" 2>&1
    fi
) </dev/null &
exit 0
