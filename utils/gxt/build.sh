#!/bin/sh
# Rebuild gamefiles/TEXT/*.gxt from these sources (same output as build.bat / gxt.exe).
cd "$(dirname "$0")"
for l in american french german italian spanish; do
    python3 gxt.py "$l.txt" "../../gamefiles/TEXT/$l.gxt"
done
if [ -f turkish.txt ]; then
    python3 gxt.py --lang turkish turkish.txt ../../gamefiles/TEXT/turkish.gxt
fi
