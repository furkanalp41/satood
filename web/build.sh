#!/usr/bin/env bash
# Tarayıcı sürümünü derler: sim/models (Trick'siz C++) + web/src/satood_wasm.cc -> web/dist/
#
#   web/dist/satood.js        WebAssembly, tek dosya (wasm ikilisi base64 olarak içinde)
#   web/dist/satood_asm.js    yedek: saf JavaScript (WebAssembly'nin engellendiği ortamlar için)
#
# Kullanım: make web   (ya da: bash web/build.sh)
# PATH'te em++ varsa onu, yoksa Docker'daki emscripten/emsdk imajını kullanır.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
EMSDK_IMAGE="${EMSDK_IMAGE:-emscripten/emsdk:3.1.74}"

EXPORTED='["_sat_configure","_sat_reset","_sat_step","_sat_rows","_sat_row_size","_sat_time","_sat_row_offset","_sat_channel_count","_sat_channel_name","_sat_channel_unit","_sat_channel_sigma","_sat_channel_lo","_sat_channel_hi","_sat_channel_kind","_sat_panel_count","_sat_panel_area","_sat_panel_normal","_sat_face_count","_sat_face_area","_sat_window_count","_sat_window_start","_sat_window_end","_sat_add_sensor_fault","_sat_add_component_fault","_sat_remove_fault","_sat_clear_faults","_malloc","_free"]'
RUNTIME='["cwrap","UTF8ToString","HEAPF64"]'

COMMON=(-O2 -std=c++17 -Wall -I sim/models
        web/src/satood_wasm.cc sim/models/*/src/*.cpp
        -sMODULARIZE=1 -sENVIRONMENT=web,worker,node
        -sEXPORTED_FUNCTIONS="$EXPORTED" -sEXPORTED_RUNTIME_METHODS="$RUNTIME"
        -sALLOW_MEMORY_GROWTH=1 -sSINGLE_FILE=1 -sFILESYSTEM=0)

build() {
    mkdir -p web/dist
    em++ "${COMMON[@]}" -sEXPORT_NAME=createSatood -o web/dist/satood.js
    em++ "${COMMON[@]}" -sEXPORT_NAME=createSatoodAsm -sWASM=0 -o web/dist/satood_asm.js
    ls -la web/dist/satood.js web/dist/satood_asm.js
}

cd "$ROOT"
if command -v em++ >/dev/null 2>&1; then
    build
else
    # Aynı betiği imajın içinde çalıştır (em++ orada PATH'te).
    docker run --rm -v "$ROOT":/src -w /src -u "$(id -u):$(id -g)" "$EMSDK_IMAGE" bash web/build.sh
fi
