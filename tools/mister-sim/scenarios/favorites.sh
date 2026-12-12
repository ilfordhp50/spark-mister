# X on a game makes it a favorite (from the gamepad, through Main or the
# fallback), it shows in the Favorites list, and X there removes it. Y opens
# the game's details. (Main sends the pad's left button as X / Space and its
# top button as Y / Tab.)
start_main
/media/fat/spark/spark_boot.sh
wait_log "found .* games" 40
sleep 3
press enter            # All games
sleep 1
press pad 308          # X on the first game
sleep 2
shot 01-favorited
grep -q "Advance Wars" /media/fat/spark/favorites.txt 2>/dev/null || fail "X didn't add a favorite"
press pad 307          # Y: the game's details
sleep 1
shot 01b-details
grep -q "spark: game details for Advance Wars" /media/fat/spark/spark.log || fail "Y didn't open the details"
press esc
press esc              # back home
press down             # Favorites tile
press enter
sleep 1
shot 02-favorites
press pad 308          # remove it
sleep 2
grep -q "Advance Wars" /media/fat/spark/favorites.txt 2>/dev/null && fail "X in Favorites didn't remove it"
grep "spark: key\|favorite" /media/fat/spark/spark.log | tail -8
