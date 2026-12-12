# Select on the pad (which Main doesn't turn into a key) opens the box art
# finder for the highlighted game; B goes back to the list.
start_main
/media/fat/spark/spark_boot.sh
wait_log "found .* games" 40
sleep 3
press enter            # All games
sleep 1
press pad 314          # Select on the first game
sleep 3
shot 01-finder
grep -q "spark: Select from" /media/fat/spark/spark.log || fail "Spark didn't see Select"
grep -q "box art finder: Advance Wars" /media/fat/spark/spark.log || fail "the finder didn't open"
press esc
sleep 1
shot 02-back
grep "Select from\|box art finder" /media/fat/spark/spark.log | tail -6
