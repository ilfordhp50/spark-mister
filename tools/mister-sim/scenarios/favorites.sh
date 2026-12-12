# X on a game makes it a favorite (from the gamepad, through Main or the
# fallback), it shows in the Favorites list, and X there removes it.
start_main
/media/fat/spark/spark_boot.sh
wait_log "found .* games" 40
sleep 3
press enter            # All games
sleep 1
press pad 307          # X on the first game
sleep 2
shot 01-favorited
grep -q "Advance Wars" /media/fat/spark/favorites.txt 2>/dev/null || fail "X didn't add a favorite"
press esc              # back home
press down             # Favorites tile
press enter
sleep 1
shot 02-favorites
press pad 307          # remove it
sleep 2
grep -q "Advance Wars" /media/fat/spark/favorites.txt 2>/dev/null && fail "X in Favorites didn't remove it"
grep "spark: key\|favorite" /media/fat/spark/spark.log | tail -8
