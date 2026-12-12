# L2/R2 jump by letter in a game list, and Start opens search, with no
# controller layout saved (Main sends no keys for L2, R2 or Start; Spark
# reads them from the pad).
start_main
/media/fat/spark/spark_boot.sh
wait_log "found .* games" 40
sleep 3
press enter            # All games
sleep 1
press pad 313          # R2: the next letter
sleep 1
shot 01-letter
grep -q "spark: jump to letter" /media/fat/spark/spark.log || fail "R2 didn't jump to a letter"
press pad 312          # L2: back
sleep 1
[ "$(grep -c 'spark: jump to letter' /media/fat/spark/spark.log)" -ge 2 ] || fail "L2 didn't jump back"
press pad 315          # Start: search
sleep 1
shot 02-search
grep -q "spark: search" /media/fat/spark/spark.log || fail "Start didn't open search"
grep "jump to letter\|spark: search" /media/fat/spark/spark.log
