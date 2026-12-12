# The right stick pages through a game list, with no controller layout saved
# (Main doesn't turn the right stick into keys; Spark reads it). The Sim Pad
# has it on Z/RZ like an 8BitDo in D-input mode.
start_main
/media/fat/spark/spark_boot.sh
wait_log "found .* games" 40
sleep 3
press enter            # All games
sleep 1
shot 01-list
echo "abs 5 255" > /tmp/simin; sleep 0.3; echo "abs 5 128" > /tmp/simin   # RZ down: page down
sleep 1
shot 02-paged
grep -q "input 65547 -> button 10" /media/fat/spark/spark.log || fail "right stick down didn't page down"
echo "abs 5 0" > /tmp/simin; sleep 0.3; echo "abs 5 128" > /tmp/simin     # RZ up: page up
sleep 1
grep -q "input 65546 -> button 9" /media/fat/spark/spark.log || fail "right stick up didn't page up"
echo "abs 2 255" > /tmp/simin; sleep 0.3; echo "abs 2 128" > /tmp/simin   # Z (sideways): nothing
sleep 1
grep -q "input 6554[45] -> " /media/fat/spark/spark.log && fail "right stick sideways did something"
grep "input 6554" /media/fat/spark/spark.log
