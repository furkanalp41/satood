#!/usr/bin/env bash
# Trick'siz zamanlayıcıyı (tests/cpp/tools/satood_run.cc) Trick imajının içinde, Trick ile aynı derleyici ve libm
# ile derler: sim/build/satood_run. sim/ dizininden çalışır. Kaynaklardan biri ikiliden yeniyse (ya da ikili yoksa)
# yeniden derler. reference_run.sh (duman testleri) ve kampanya koşucusu (ön koşu) kullanır.
set -euo pipefail

bin=build/satood_run
mkdir -p build
if [ ! -x "$bin" ] || [ -n "$(find models ../tests/cpp/tools -type f -newer "$bin" -print -quit)" ]; then
    # Önce geçici ada derle, sonra yerine taşı: paralel koşular yarım bir ikiliyi çalıştırmasın.
    g++ -O2 -std=c++17 -Wall -I models ../tests/cpp/tools/satood_run.cc models/*/src/*.cpp -o "$bin.tmp.$$"
    mv "$bin.tmp.$$" "$bin"
fi
