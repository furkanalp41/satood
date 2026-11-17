#!/usr/bin/env bash
# Trick'siz referans koşu — Trick imajının içinde, sim/ dizininden çalışır (`make run-nominal` ve `make run-fault`
# çağırır; ikincisi "RUN_fault" argümanıyla).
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
run="${1:-RUN_nominal}"
if [ "$run" = RUN_nominal ]; then
    "$bin" --out RUN_nominal/host_telemetry.csv
else
    # Arızalı koşu (make run-fault): Trick'in okuduğu faults.json'dan aynı arızalar, etiket sütunları ve olay
    # listesiyle; ayrıca aynı tohumla arızasız koşu (ilk arızadan önceki satırlar onunla bit-aynı olmalı).
    mapfile -t fault_args < <(python3 scripts_in_image/fault_args.py "$run/faults.json")
    "$bin" --out "$run/host_telemetry.csv" --labels --events "$run/host_events.json" "${fault_args[@]}"
    "$bin" --out "$run/host_nominal.csv"
fi
