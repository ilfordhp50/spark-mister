# Spark starts at boot, launches a game, and comes back when the player
# quits it (a tap on the OSD's Reboot reloads menu.rbf).
start_main
/media/fat/spark/spark_boot.sh
wait_log "on screen" 30
wait_log "found .* games" 30
sleep 3
shot 01-home
expect_state fb linux "Spark should be on screen at boot"

press enter          # All games (first tile; nothing played yet)
sleep 2
shot 02-all-games
press enter          # first game
wait_core GBA 60
sleep 5
shot 03-game
expect_state fb off "the core's picture should be on screen"

cmd load_core menu.rbf
wait_core MENU 60
wait_log "pressed F9 until tty1 was active: yes" 40
sleep 3
shot 04-back
expect_state fb linux "Spark should be back after the game"
grep -q "Advance Wars" /media/fat/spark/recent.txt || fail "the game isn't in recent.txt"
