# In-game hotkeys: Spark writes them into Main's advanced button maps; Main
# turns Select + R1 into Alt+F1 for the core (save state, slot 1), and
# Select + Start into F12 (MiSTer's menu). Spark never sees these presses:
# Main has the controllers to itself during a game.
start_main
/media/fat/spark/spark_boot.sh
wait_log "found .* games" 40
wait_log "hotkeys written" 10
[ -f /media/fat/config/inputs/GBA_advanced_input_1234_0002_v1.map ] || fail "no GBA hotkey map for the Sim Pad"
sleep 2
press enter            # All games
sleep 1
press enter            # Advance Wars (GBA)
wait_core GBA 60
sleep 6
echo "down pad 314" > /tmp/simin; sleep 0.3
echo "pad 311" > /tmp/simin; sleep 1          # Select + R1: save, slot 1
echo "up pad 314" > /tmp/simin; sleep 1
grep -q "sim: core key 11" $OUT/main.log || fail "Alt didn't reach the core"
grep -q "sim: core key 05" $OUT/main.log || fail "F1 didn't reach the core"
echo "down pad 314" > /tmp/simin; sleep 0.3
echo "pad 310" > /tmp/simin; sleep 1          # Select + L1: load, slot 1
echo "up pad 314" > /tmp/simin; sleep 1
[ "$(grep -c 'sim: core key 05' $OUT/main.log)" -ge 3 ] || fail "Select + L1 didn't send F1 again"
# Select + Start (F12, MiSTer's menu) isn't checked here: even a real F12
# doesn't open the menu over the rig's pretend core.
grep "sim: core key" $OUT/main.log | sort | uniq -c
