#!/bin/sh
# A pretend 1retro-mister for Spark's tests: answers the commands Spark uses,
# with --json, keeping its state in --state-dir. The MiSTer is "linked" on
# the second `login --poll` after `login --start`.
st=/tmp/fake-1retro
json=0
while [ $# -gt 0 ]; do
    case "$1" in
        --json) json=1; shift ;;
        --state-dir) st="$2"; shift 2 ;;
        *) break ;;
    esac
done
mkdir -p "$st"
cmd="$1"; shift || true
echo "$cmd $*" >> "$st/calls.log"
now=$(date +%s)
res() { echo "{\"event\":\"result\",\"time\":$now,\"command\":\"$cmd\",\"ok\":true,\"data\":$1}"; }
err() { echo "{\"event\":\"result\",\"time\":$now,\"command\":\"$cmd\",\"ok\":false,\"error\":{\"code\":\"$1\",\"message\":\"$2\"}}"; exit 1; }
get() { [ -f "$st/set.$1" ] && cat "$st/set.$1" || echo "$2"; }
# Like the real tool: while the watcher runs, it answers nothing else.
if [ -f "$st/running" ] && [ "$cmd" != daemon ]; then
    echo "refused $cmd" >> "$st/calls.log"
    err daemon_running "The background watcher is running and holds this MiSTer's state."
fi
case "$cmd" in
    status)
        if [ -f "$st/linked" ]; then
            res "{\"account\":{\"username\":\"player\"},\"signed_in\":true,\"last_sync_at\":$(cat "$st/last_sync" 2>/dev/null || echo null),\"saves_tracked\":$(cat "$st/saves" 2>/dev/null || echo 0),\"version\":\"0.13.0\"}"
        else
            res '{"account":null,"signed_in":false,"last_sync_at":null,"saves_tracked":0,"version":"0.13.0"}'
        fi ;;
    login)
        case "$1" in
            --start) rm -f "$st/polls"; res '{"link":"https://device.1retro.com/D8X4M2QA","device_code":"D8X4M2QA","token":"SECRET-TOKEN-NEVER-SHOWN","user_code":"K7Q2","expires_in_seconds":900,"poll_interval_seconds":2}' ;;
            --poll)
                n=$(( $(cat "$st/polls" 2>/dev/null || echo 0) + 1 )); echo $n > "$st/polls"
                if [ $n -ge 2 ]; then touch "$st/linked"; res '{"linked":true,"account":{"username":"player"}}'
                else res '{"linked":false}'; fi ;;
            --check) [ -f "$st/linked" ] && res '{"linked":true}' || err not_signed_in "Not logged in." ;;
        esac ;;
    logout) rm -f "$st/linked"; res '{}' ;;
    sync)
        [ -f "$st/linked" ] || err not_signed_in "Not logged in."
        for i in 1 2 3; do echo "{\"event\":\"progress\",\"message\":\"Hashing local ROMs\",\"pos\":$i,\"len\":3}"; done
        echo "{\"event\":\"activity\",\"time\":$now,\"kind\":\"Uploaded\",\"save_path\":\"saves/SNES/Chrono Trigger (USA).sav\"}"
        echo "{\"event\":\"activity\",\"time\":$now,\"kind\":\"Uploaded\",\"save_path\":\"saves/GBA/Metroid Fusion (USA).sav\"}"
        echo "{\"event\":\"activity\",\"time\":$now,\"kind\":\"Downloaded\",\"save_path\":\"saves/PSX/Final Fantasy VII (USA).sav\"}"
        echo "{\"event\":\"activity\",\"time\":$now,\"kind\":\"SaveStateDownloaded\",\"save_path\":\"savestates/SNES/Super Metroid (USA)_1.ss\"}"
        echo $now > "$st/last_sync"; echo 23 > "$st/saves"
        res '{}' ;;
    daemon)
        case "$1" in
            status) r=false; [ -f "$st/running" ] && r=true; res "{\"running\":$r,\"at_boot\":$(get watch_at_boot false),\"pid\":null}" ;;
            start) touch "$st/running"; res '{"started":true}' ;;
            stop) s=false; [ -f "$st/running" ] && s=true; rm -f "$st/running"; res "{\"stopped\":$s}" ;;
        esac ;;
    settings)
        case "$1" in
            set) echo "$3" > "$st/set.$2"; res "{\"key\":\"$2\",\"value\":\"$3\"}" ;;
            *)
                ch='[{"label":"Follow the account","value":"default"},{"label":"On","value":"on"},{"label":"Off","value":"off"}]'
                res "{\"settings\":[{\"key\":\"watch_at_boot\",\"label\":\"Start watching at boot\",\"type\":\"bool\",\"value\":$(get watch_at_boot false)},{\"key\":\"screenshots\",\"label\":\"Upload screenshots\",\"type\":\"choice\",\"choices\":$ch,\"value\":\"$(get screenshots default)\"},{\"key\":\"savestates\",\"label\":\"Sync save states\",\"type\":\"choice\",\"choices\":$ch,\"value\":\"$(get savestates default)\"}]}" ;;
        esac ;;
    *) err unknown "unknown command $cmd" ;;
esac
