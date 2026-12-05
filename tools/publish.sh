#!/bin/bash
# Owner/tech lead: update the public repo (ericvogel84/deckhand-public) from local main with private details scrubbed.
#   bash tools/publish.sh            (builds the scrubbed copy and shows the scan; nothing is pushed)
#   bash tools/publish.sh --push     (same, then pushes; refuses unless the scan is clean)
# The scrub lists live outside the repo: ~/.config/deckhand/publish-replace.txt and publish-mailmap.txt.
# Scrubbing is deterministic, so old commits keep their ids and the push is a normal fast-forward.
set -euo pipefail
cd "$(dirname "$0")/.."
CFG="$HOME/.config/deckhand"
OUT="$HOME/.cache/deckhand-publish"
command -v git-filter-repo >/dev/null || { echo "needs git-filter-repo (brew install git-filter-repo)" >&2; exit 1; }
rm -rf "$OUT"
git clone -q --no-local --single-branch --branch main . "$OUT"
cd "$OUT"
git filter-repo --force --replace-text "$CFG/publish-replace.txt" --replace-message "$CFG/publish-replace.txt" \
  --mailmap "$CFG/publish-mailmap.txt" >/dev/null
python3 - "$CFG/deckhand.conf" "$CFG/publish-replace.txt" <<'PY'
import subprocess, sys
needles = [l.split('==>')[0] for l in open(sys.argv[2]).read().splitlines() if '==>' in l]
for line in open(sys.argv[1]).read().splitlines():
    if '=' in line and not line.lstrip().startswith('#'):
        k, v = [x.strip() for x in line.split('=', 1)]
        if k in ('ha_token', 'wifi_password', 'wifi_ssid') and len(v) > 2: needles.append(v)
blob = subprocess.run(['git', 'log', '--all', '-p', '--format=%an %ae %B'], capture_output=True, text=True, errors='replace').stdout
bad = sum(1 for n in needles if n in blob)
print('scan: clean' if bad == 0 else f'scan: {bad} private item(s) still present')
sys.exit(1 if bad else 0)
PY
if [ "${1:-}" = "--push" ]; then
  git remote add origin https://github.com/ericvogel84/deckhand-public.git
  git push origin main
fi
