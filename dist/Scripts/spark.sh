#!/bin/bash
# Spark: start it now, from MiSTer's Scripts menu.
# Spark keeps running after you play a game and comes back when you quit it.
SPARK_DIR=/media/fat/spark

if [ ! -x "$SPARK_DIR/spark" ]; then
    echo "Spark isn't installed: $SPARK_DIR/spark is missing."
    exit 1
fi

# Main has switched to the Linux screen to run this script; Spark reloads
# the menu first so the menu button keeps working (see platform_mister.cpp).
export SPARK_FB_READY=1
LOG="$SPARK_DIR/spark.log"
# Keep the previous run's log too: it may explain a freeze before a reboot.
[ -f "$LOG" ] && mv -f "$LOG" "$LOG.old"
echo "Starting Spark..."
echo "(If this stays on screen, Spark is stuck. Its log is spark/spark.log on the SD card.)"
echo "--- spark.sh $(date) ---" >"$LOG"
"$SPARK_DIR/spark" 2>>"$LOG"
status=$?
if [ $status -ne 0 ]; then
    echo "Spark stopped with an error ($status)."
    echo "The last lines of spark/spark.log:"
    tail -n 8 "$LOG"
fi
