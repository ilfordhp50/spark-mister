#!/bin/bash
# Spark: start it now, from MiSTer's Scripts menu.
# Spark keeps running after you play a game and comes back when you quit it.
SPARK_DIR=/media/fat/spark

if [ ! -x "$SPARK_DIR/spark" ]; then
    echo "Spark isn't installed: $SPARK_DIR/spark is missing."
    exit 1
fi

# Main has already switched to the Linux screen to run this script.
export SPARK_FB_READY=1
echo "Starting Spark..."
echo "(If this stays on screen, Spark is stuck: the log is /tmp/spark.log)"
echo "--- spark.sh $(date) ---" >>/tmp/spark.log
"$SPARK_DIR/spark" 2>>/tmp/spark.log
status=$?
if [ $status -ne 0 ]; then
    echo "Spark stopped with an error ($status)."
    echo "The last lines of /tmp/spark.log:"
    tail -n 8 /tmp/spark.log
fi
