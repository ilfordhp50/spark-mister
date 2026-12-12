# Settings > Controller setup with the Sim Pad, A and B swapped on purpose.
# Afterwards Spark must read the pad with that layout (not Main's keys).
start_main
/media/fat/spark/spark_boot.sh
wait_log "found .* games" 40
sleep 3
press down; press right; press enter   # Settings tile
sleep 1
press down; press down; press down; press down; press down; press down; press enter   # Controller setup (7th row)
sleep 1
shot 01-setup
press hat 0 -1; press hat 0 1; press hat -1 0; press hat 1 0   # Up Down Left Right
press pad 305          # "A" = the east button
press pad 304          # "B" = the south button
press pad 307; press pad 308; press pad 310; press pad 311   # X Y L1 R1
press pad 312; press pad 313                                # L2 R2
press pad 315          # Start
press pad 314          # Select
sleep 1
shot 02-try-it
press pad 315          # Start saves
sleep 2
shot 03-saved
grep -q "^305=A" /media/fat/spark/controllers.ini 2>/dev/null || fail "layout not saved"
press pad 305          # A (east) closes the message
sleep 1
press pad 304          # B (south) leaves Settings
sleep 1
shot 04-home
grep -q "input 305 -> button 5" /media/fat/spark/spark.log || fail "east button wasn't A"
grep -q "input 304 -> button 6" /media/fat/spark/spark.log || fail "south button wasn't B"
grep -q "Sim Pad.*controller with sticks" /media/fat/spark/spark.log || fail "the pad's right stick wasn't seen"
grep "setup\|controller\|pad 1234" /media/fat/spark/spark.log | tail -20
# Emergency reset: hold Select + Start for 3 seconds. The swapped layout
# must be gone and the usual one back (south = A again).
echo "down pad 314" > /tmp/simin; sleep 0.2; echo "down pad 315" > /tmp/simin
sleep 4
echo "up pad 315" > /tmp/simin; sleep 0.2; echo "up pad 314" > /tmp/simin
sleep 1
shot 05-reset
grep -q "reset to the usual layout" /media/fat/spark/spark.log || fail "Select + Start didn't reset the layout"
[ -f /media/fat/spark/controllers.ini ] && fail "controllers.ini still there after the reset"
grep "Select + Start\|reset to the usual" /media/fat/spark/spark.log
