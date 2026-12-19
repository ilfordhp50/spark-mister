# Apps > Cores starts a core with nothing loaded, and Spark comes back when
# the player leaves it.
start_main
/media/fat/spark/spark_boot.sh
wait_log "on screen" 30
wait_log "found .* games" 30
sleep 3

press down           # the second row of buttons
press right
press right          # Apps
press enter
sleep 1
press enter          # Cores
sleep 2
shot 01-cores
press enter          # the first computer: Amiga
wait_log "starting the Amiga core with nothing loaded" 20
wait_core MINIMIG 60
sleep 3
shot 02-core
expect_state fb off "the core's picture should be on screen"

cmd load_core menu.rbf
wait_core MENU 60
wait_log "pressed F9 until tty1 was active: yes" 40
sleep 3
shot 03-back
expect_state fb linux "Spark should be back after the core"
