#!/bin/sh
# Metal smoke test. Use a fresh profile and leave the normal saves alone.
# Start a local skirmish, buy the first Federation ship, then accelerate.
set -eu
cd "$(dirname "$0")/../.."
mkdir -p work
out=$(mktemp -d "$PWD/work/metal-test.XXXXXX")
echo "Log and screenshots in $out"
# Stress mode removes display pacing and raises the purchase budget.
case ${1:-} in
    --fleet)
        mode=--headless
        interval=4
        set -- --click 795,532@33 --click 795,532@34 \
            --click 795,532@35 --click 820,114@37 --click 820,650@40 --key 32@50 ;;
    '')
        mode=--free-mouse
        interval=3
        set -- --click 820,114@35 --click 820,650@38 --key 32@49 ;;
    *) echo "Usage: $0 [--fleet]" >&2; exit 2 ;;
esac
set -- --click 766,650@23 --move 930,540@24 --click 510,588@26 --move 930,540@28 --click 795,532@32 "$@"
if [ "$mode" = --headless ]; then
    set -- --click 827,451@21 "$@"
fi
rc=0
STL_USER="$out/user" STL_FRAME_STATS=1 HLE_PRESENTTRACE=1 \
    ./Play.command "$mode" --mute --language fr --resolution 1024x768 --watchdog 76 \
    --shot "$out/menu.bmp" --shot-after 4 --shot-every "$interval" \
    --key 32@3 --key 32@5 --key 32@7 --key 32@9 --key 32@11 --key 32@13 --key 32@15 --key 32@17 \
    --click 512,408@20 "$@" --key 0xBB@53 >"$out/run.log" 2>&1 || rc=$?
python3 -I - "$out/run.log" "$rc" <<'PY'
from pathlib import Path
import re
from statistics import mean
import sys

log = Path(sys.argv[1]).read_text(errors='replace')
if sys.argv[2] != '4' or '[watchdog]' not in log:
    sys.exit('Run ended before the watchdog')
for error in ('=== fault', 'FATAL', 'command error:', 'archive write failed', 'shader: ', 'pipeline: '):
    if error in log:
        sys.exit('Check run.log for ' + error)
if '750 frames at' not in log.partition('35.0s click')[2]:
    sys.exit('Skirmish loading sequence missing')
battle = log.partition('53.0s key 187')[2]
samples = re.findall(r'\[frame\] ([\d.]+) fps, longest ([\d.]+) ms, (\d+) over', battle)
gpu = re.findall(r'\[metal\] (?:direct|SDL|offscreen) GPU ([\d.]+) ms', battle)
if len(samples) < 10 or not gpu:
    sys.exit('Not enough combat samples')
fps, worst, late = zip(*samples)
print('Combat avg %.1f fps, longest %.1f ms, %d frames over 25 ms, GPU avg %.2f ms' %
      (mean(map(float, fps)), max(map(float, worst)), sum(map(int, late)), mean(map(float, gpu))))
print([line for line in log.splitlines() if 'shader jobs' in line][-1])
PY
