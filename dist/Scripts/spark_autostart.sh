#!/bin/bash
# Spark: turn "start Spark when the MiSTer boots" on or off.
# Run it once to turn it on, again to turn it off.
#
# It adds (or removes) one line in /media/fat/linux/user-startup.sh.
# To skip Spark for one boot, press B while the Spark logo shows.
# If Spark ever gets in the way, create the file /media/fat/spark/safe_mode
# (from a PC, or over SSH) and the MiSTer boots straight to its own menu.
STARTUP=/media/fat/linux/user-startup.sh
LINE='[ -x /media/fat/spark/spark_boot.sh ] && /media/fat/spark/spark_boot.sh # Spark'

if [ ! -x /media/fat/spark/spark_boot.sh ]; then
    echo "Spark isn't installed: /media/fat/spark/spark_boot.sh is missing."
    exit 1
fi

if [ -f "$STARTUP" ] && grep -q "spark_boot.sh" "$STARTUP"; then
    sed -i '/spark_boot\.sh/d' "$STARTUP"
    echo "Spark at boot: OFF"
    echo "The MiSTer will start in its usual menu."
else
    if [ ! -f "$STARTUP" ]; then
        printf '#!/bin/sh\n\n' > "$STARTUP"
    fi
    echo "$LINE" >> "$STARTUP"
    echo "Spark at boot: ON"
    echo "Spark starts a few seconds after the MiSTer menu appears."
    echo "Press B while the Spark logo shows to get the MiSTer menu instead."
fi
sync
