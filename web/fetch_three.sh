#!/usr/bin/env bash
# three.js'i (r160, MIT) web/dist/three.min.js olarak indirir ve sağlama toplamını doğrular.
# Depoya girmez (web/dist/ .gitignore'da); sürüm ve özet burada sabit.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$ROOT/web/dist/three.min.js"
URL="https://cdnjs.cloudflare.com/ajax/libs/three.js/0.160.0/three.min.js"
SHA="170c6789f43217c96b3170f4b42fafe135de7f7cd48497a4218f9757ee1d49fa"
mkdir -p "$(dirname "$OUT")"
if [ -f "$OUT" ] && echo "$SHA  $OUT" | sha256sum -c --status; then exit 0; fi
curl -fsSL --max-time 120 -o "$OUT.tmp" "$URL"
echo "$SHA  $OUT.tmp" | sha256sum -c --status || { echo "three.min.js sağlama toplamı tutmuyor" >&2; rm -f "$OUT.tmp"; exit 1; }
mv "$OUT.tmp" "$OUT"
echo "indirildi: web/dist/three.min.js"
