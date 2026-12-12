# A controller set up before setup asked for Select: its saved layout has no
# Select, so Select falls back to the usual button and still opens the finder.
printf '[1234:0002]\nname=Sim Pad\n304=A\n305=B\n307=X\n308=Y\n310=L\n311=R\n315=Start\n' > /media/fat/spark/controllers.ini
start_main
/media/fat/spark/spark_boot.sh
wait_log "found .* games" 40
sleep 3
press pad 304          # A: All games (read from the pad: it has a layout)
sleep 1
press pad 314          # Select on the first game
sleep 3
shot 01-finder
grep -q "box art finder: Advance Wars" /media/fat/spark/spark.log || fail "Select didn't open the finder"
grep "input 314\|box art finder" /media/fat/spark/spark.log | tail -4
