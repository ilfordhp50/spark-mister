# Spark started from MiSTer's Scripts menu: the menu button must still open
# MiSTer's menu (Main ignores it while a script holds the console), and a
# game started from there must bring Spark back when it ends.
start_main
press f12
sleep 2
osd_system
osd_pick Scripts
osd_pick "Yes, and"
osd_pick spark
wait_log "on screen" 60
wait_log "found .* games" 30
sleep 3
shot 01-spark
expect_state fb linux "Spark should be on screen"

press f12            # MiSTer's menu over Spark
sleep 3
shot 02-menu-button
expect_state osd 1 "the menu button should open MiSTer's menu over Spark"

# Play a game from MiSTer's own menu: Console > SNES core.
osd_pick Console
osd_pick SNES
wait_core SNES 60
sleep 5
shot 03-game
expect_state fb off "the core's picture should be on screen"

# Quit it with a tap on Reboot.
press f12
sleep 2
osd_pick Reboot
wait_core MENU 60
wait_log "pressed F9 until tty1 was active: yes" 40
sleep 3
shot 04-back
expect_state fb linux "Spark should be back after the game"
