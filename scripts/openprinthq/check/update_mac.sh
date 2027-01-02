#!/bin/bash
# update_mac.sh DMG SHELF STEP...   practices updates with the real app on a Mac where OpenPrintHQ has no settings yet
# DMG is the version it starts from; SHELF holds a folder for each version that can come out, made with release.py --from
# http://127.0.0.1:18090/norjms/openprinthq-slicer/releases/download/v. The installed app is not touched: a copy runs from
# a folder of its own, where the update replaces it. fresh.py runs first; the settings folder is removed at the end.
# "settings" as the first step runs settings_app.py instead, on a SHELF from `settings.py shelf`.
set -e
DMG=$(realpath "$1"); SHELF=$(realpath "$2"); shift 2; HERE=$(cd "$(dirname "$0")" && pwd); PORT=18090
CONF="$HOME/Library/Application Support/OpenPrintHQ"; [ ! -e "$CONF" ] || { echo "$CONF is there already"; exit 2; }
R=$(mktemp -d "$HOME/ophq-practice.XXXXXX"); mkdir -p "$R"/{releases,app,files}; ln -s "$SHELF" "$R/shelf"
M=$(hdiutil attach -nobrowse -readonly -mountrandom /tmp "$DMG" | awk '/\/tmp\//{print $NF}' | tail -1); ditto "$M/OpenPrintHQ.app" "$R/app/OpenPrintHQ.app"; hdiutil detach "$M" >/dev/null
python3 "$HERE/practice_github.py" "$R/releases" $PORT > "$R/github.log" 2>&1 & W=$!
end() { kill $W 2>/dev/null || true; pkill -f "^$R/app/" || true; sleep 2; if [ -n "$KEEP" ]; then echo "left: $R and $CONF"; else mv "$CONF" "$R/settings"; [ "$rc" = 0 ] && find "$R" -delete || echo "logs: $R"; fi; }
rc=1; trap end EXIT
export APP="/usr/bin/open -n -a '$R/app/OpenPrintHQ.app' --args" APP_CONF="$CONF" APP_FILES="$R/files" PRACTICE="$R" PYTHONDONTWRITEBYTECODE=1 PRINTER="Bambu Lab H2C 0.4 nozzle"
export APP_SET="{\"update_branch\": \"nightly\", \"update_by_itself\": \"true\", \"version_check_url\": \"http://127.0.0.1:$PORT/repos/norjms/openprinthq-slicer/releases\", \"orca_updater_url\": \"http://127.0.0.1:$PORT/norjms/openprinthq-slicer/releases/download/settings/settings.json\"}"
STEPS=update_app.py; if [ "$1" = settings ]; then STEPS=settings_app.py; shift; fi
python3 "$HERE/fresh.py" && python3 "$HERE/$STEPS" "$@" && rc=0
defaults read "$R/app/OpenPrintHQ.app/Contents/Info" CFBundleShortVersionString
exit $rc
