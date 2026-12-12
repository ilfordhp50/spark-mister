# Spark at boot; the player opens MiSTer's menu over Spark and runs a script
# (here spark_autostart). This froze MiSTer when Spark kept the screen.
start_main
/media/fat/spark/spark_boot.sh
wait_log "on screen" 30
wait_log "found .* games" 30
sleep 3

press f12
sleep 3
shot 01-menu-over-spark
expect_state osd 1 "the menu button should open MiSTer's menu over Spark"
wait_log "hidden" 10

osd_system
osd_pick Scripts
osd_pick "Yes, and"
osd_pick spark_autostart
sleep 8
shot 02-script
grep -q "spark_boot.sh" /media/fat/linux/user-startup.sh 2>/dev/null || fail "spark_autostart didn't run"

press enter          # "Press any key to continue"
sleep 3
shot 03-after-script
expect_state osd 1 "MiSTer's menu should be back after the script"
press down
sleep 1
[ -n "$(osd_selected)" ] || fail "MiSTer's menu doesn't respond after the script"
