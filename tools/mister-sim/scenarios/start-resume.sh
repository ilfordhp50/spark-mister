# Settings > When Spark starts = Last game played: at boot Spark starts the
# most recent game by itself, and comes back when it ends.
mkdir -p /media/fat/spark
printf 'start_with=resume\n' > /media/fat/spark/settings.ini
printf 'SNES\t/media/fat/games/SNES/Chrono Trigger (USA).sfc\n' > /media/fat/spark/recent.txt
start_main
/media/fat/spark/spark_boot.sh
wait_core SNES 60
wait_log "resuming Chrono Trigger" 5
sleep 3
shot 01-resumed
expect_state fb off "the game should be running"
cmd load_core menu.rbf
wait_core MENU 60
wait_log "pressed F9 until tty1 was active: yes" 40
sleep 3
shot 02-back
expect_state fb linux "Spark should be back after the game"
grep -c "resuming" /media/fat/spark/spark.log | grep -qx 1 || fail "Spark resumed the game again after it ended"
