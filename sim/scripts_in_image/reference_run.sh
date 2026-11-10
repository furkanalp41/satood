#!/usr/bin/env bash
# Trick'siz referans koşu — Trick imajının içinde, sim/ dizininden çalışır (`make run-nominal` çağırır).
# Spacecraft zamanlayıcısını (sim/models/system) Trick ile aynı derleyici ve libm ile derler, RUN_nominal ile aynı
# varsayılanlarla koşturur ve telemetriyi RUN_nominal/host_telemetry.csv'ye yazar. scripts/sim_smoke_check.py
# bu dosyayı Trick'in log_telemetry.csv'si ile karşılaştırır (S_define ↔ Spacecraft.cpp ayrışması burada yakalanır).
set -euo pipefail

bin=build/satood_run
mkdir -p build
# Kaynaklardan biri ikiliden yeniyse (ya da ikili yoksa) yeniden derle.
if [ ! -x "$bin" ] || [ -n "$(find models ../tests/cpp/tools -type f -newer "$bin" -print -quit)" ]; then
    g++ -O2 -std=c++17 -Wall -I models ../tests/cpp/tools/satood_run.cc models/*/src/*.cpp -o "$bin"
fi
"$bin" --out RUN_nominal/host_telemetry.csv
