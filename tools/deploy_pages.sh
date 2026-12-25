#!/usr/bin/env bash
# Web-Editor auf GitHub Pages (Branch gh-pages) veroeffentlichen: https://dtnprt.github.io/OpenGE150
# Aufruf im Repo-Wurzelordner (dort liegen editor/ und demo/). Ueberschreibt den Branch gh-pages mit dem aktuellen Stand.
set -euo pipefail
ROOT=$(git rev-parse --show-toplevel)
python3 "$ROOT/tools/make_webfw.py" --check          # Firmware vorhanden, unbeschaedigt, eigener Boot-Header
T=$(mktemp -d)
cp -r "$ROOT/editor/." "$T/"
rm -rf "$T/test" "$T/README.md"
mkdir -p "$T/demo"
cp "$ROOT/demo/A2.nam" "$ROOT/demo/demo_cab.wav" "$ROOT/demo/LICENSE-NeuralAmpModelerCore.txt" "$T/demo/"
touch "$T/.nojekyll"
cd "$T" && git init -q -b gh-pages && git add -A
git -c user.name="${GIT_AUTHOR_NAME:-OpenGE150}" -c user.email="${GIT_AUTHOR_EMAIL:-noreply@example.invalid}" commit -q -m "Deploy web editor"
git push -f "${PAGES_REMOTE:-https://github.com/dtnprt/OpenGE150.git}" gh-pages
rm -rf "$T"
