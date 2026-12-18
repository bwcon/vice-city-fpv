#!/bin/sh
# Renders the spare logo, assets/logo/logo.html, to the file that you name. Needs Chrome and Python with Pillow.
# Usage, from the repository folder: sh tools/render_logo.sh [output] [#names]
# With #names, the Betaflight and EdgeTX logos become plain text. Set CHROME for another browser path.
set -e
chrome=${CHROME:-"C:/Program Files/Google/Chrome/Application/chrome.exe"}
root=$(pwd -W 2>/dev/null || pwd)
tmp=$(mktemp -d); t=$(cd "$tmp" && (pwd -W 2>/dev/null || pwd))
"$chrome" --headless=new --disable-gpu --hide-scrollbars --allow-file-access-from-files --user-data-dir="$t/profile" \
  --virtual-time-budget=3000 --window-size=1600,1000 --force-device-scale-factor=2 --screenshot="$t/logo.png" "file:///$root/assets/logo/logo.html$2"
i=0; while [ ! -s "$t/logo.png" ] && [ $i -lt 20 ]; do sleep 1; i=$((i+1)); done   # Chrome on Windows returns early
sleep 1
python -c "import sys; from PIL import Image; Image.open(sys.argv[1]).convert('RGB').crop((0,0,3200,1800)).resize((1600,900), Image.LANCZOS).save(sys.argv[2], quality=90, optimize=True)" "$t/logo.png" "${1:?name the output file}"
