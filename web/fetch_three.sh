#!/usr/bin/env bash
# three.js'i (r160, MIT) web/dist/three.min.js olarak indirir ve sağlama toplamını doğrular.
# Depoya girmez (web/dist/ .gitignore'da); sürüm ve özet burada sabit.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$ROOT/web/dist/three.min.js"
URL="https://cdnjs.cloudflare.com/ajax/libs/three.js/0.160.0/three.min.js"
SHA="170c6789f43217c96b3170f4b42fafe135de7f7cd48497a4218f9757ee1d49fa"
# Özet taşınabilir biçimde hesaplanır ve dizge olarak karşılaştırılır: GNU `sha256sum -c --status` macOS'taki BSD
# sürümünde yok (PR #74 incelemesi). Sırayla: sha256sum (GNU/BSD), shasum (Perl; macOS'ta hep var), openssl.
digest() {
  if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | awk '{print $1}'
  elif command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1" | awk '{print $1}'
  elif command -v openssl >/dev/null 2>&1; then openssl dgst -sha256 "$1" | awk '{print $NF}'
  else echo "sha256 hesaplayacak araç yok (sha256sum, shasum ya da openssl gerekli)" >&2; return 1; fi
}
mkdir -p "$(dirname "$OUT")"
if [ -f "$OUT" ] && [ "$(digest "$OUT")" = "$SHA" ]; then exit 0; fi
curl -fsSL --max-time 120 -o "$OUT.tmp" "$URL"
GOT="$(digest "$OUT.tmp")"
if [ "$GOT" != "$SHA" ]; then
  echo "three.min.js sağlama toplamı tutmuyor (beklenen $SHA, gelen $GOT)" >&2
  rm -f "$OUT.tmp"
  exit 1
fi
mv "$OUT.tmp" "$OUT"
echo "indirildi: web/dist/three.min.js"
