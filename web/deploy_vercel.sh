#!/usr/bin/env bash
# Statik siteyi Vercel'e yollar. Yalnız sayfanın çalışması için gerekenler gider (kaynak, test ve derleme ara
# ürünleri gitmez). Önce: make web. Kullanım: web/deploy_vercel.sh [--prod]
# Arama motorlarına kapalıdır (vercel.json: X-Robots-Tag noindex). Yayından kaldırma: vercel remove satood-demo
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
stage="$(mktemp -d)/satood-demo"
mkdir -p "$stage/dist"
cp "$here"/index.html "$here"/app.css "$here"/app.js "$here"/scene3d.js "$here"/vercel.json "$stage"/
cp -r "$here"/assets "$stage"/
cp "$here"/dist/satood.js "$here"/dist/satood_asm.js "$here"/dist/three.min.js "$stage"/dist/
[ -f "$here"/dist/satood.wasm ] && cp "$here"/dist/satood.wasm "$stage"/dist/
[ -d "$here"/.vercel ] && cp -r "$here"/.vercel "$stage"/
cd "$stage"
vercel deploy --yes "$@"
[ -d "$stage"/.vercel ] && { rm -rf "$here"/.vercel; cp -r "$stage"/.vercel "$here"/; }
