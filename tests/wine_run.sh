#!/bin/sh
# wine_run.sh GAMEDIR [screenshot.png delay [key]] - run the stand-in game under a clean Wine environment
cd "$1" || exit 1
run() { env -i HOME=/root PATH="$PATH" LANG=C.UTF-8 DISPLAY=${DISPLAY:-:7} WINEPREFIX=${WINEPREFIX:-/tmp/claude-0/wtest/p} WINEDEBUG=-all WINEDLLOVERRIDES="dinput8=n,b" timeout 40 /usr/lib/wine/wine64 NieRAutomata.exe; }
if [ -n "$2" ]; then run & sleep "$3"; import -window root "$2"; [ -n "$4" ] && xdotool $4; wait; else run; fi
