#!/usr/bin/env python3
"""Kampanya koşusu duman testi — `make run-campaign` çalıştırır (T22).

Duman reçetesini (configs/campaign/smoke.yaml: her aileden bir arıza + iki rejimden birer arızasız koşu) Trick
arka ucuyla baştan sona üretir, sonra her koşuyu **aynı params.json** ile Trick'siz zamanlayıcıda (aynı imajda
derlenen `satood_run --params`) yeniden koşturur. Kontroller:

  1. Tek parametre yolu: 50 kanal + 5 etiket sütunu her satırda bit-aynı, olay listeleri aynı. Trick tarafındaki
     uygulayıcı (sim/Modified_data/campaign_params.py) ile Trick'siz taraftaki (tests/cpp/tools/run_params.hh) bir
     anahtarı farklı okursa burada çıkar.
  2. Başlangıç durumu uygulanmış: t = 0 satırındaki sıcaklıklar ve SoC tahmini params.initial ile uyumlu;
     tutulmada başlayan koşu dahil hiçbir koşu ilk saniyelerde yönelimsiz değil.
  3. Ham dizin T23 sözleşmesine uyuyor: dönüştürücünün bütün denetimleri (şema, zaman ekseni, etiket ↔ olay ↔
     params) her koşuda temiz.
  4. Kaldığı yerden devam: ikinci çağrı hiçbir koşuyu yeniden üretmez.
"""

from __future__ import annotations

import json
import shutil
import subprocess
import sys
from pathlib import Path

import numpy as np

from satood.campaign import TrickBackend, load_recipe, make_plan, run_campaign
from satood.io import convert
from satood.schema_gen import CHANNEL_NAMES, LABEL_COLUMNS

REPO = Path(__file__).resolve().parents[1]
RAW = REPO / "sim/RUN_campaign/raw"
NODES = ["th.t_px", "th.t_mx", "th.t_py", "th.t_my", "th.t_pz", "th.t_mz", "th.t_batt", "th.t_obc", "th.t_payload",
         "th.t_rw"]


def main() -> None:
    errors: list[str] = []
    recipe = load_recipe(REPO / "configs/campaign/smoke.yaml")
    plan = make_plan(recipe)
    shutil.rmtree(RAW, ignore_errors=True)
    backend = TrickBackend()
    summary = run_campaign(recipe, RAW, backend, jobs=4, report=lambda line: None)
    if summary.failed or summary.done != len(plan):
        print("KAMPANYA DUMAN TESTİ BAŞARISIZ: koşular üretilemedi\n  - " +
              "\n  - ".join(f"{k}: {v}" for k, v in summary.failed.items()))
        sys.exit(1)

    # Aynı params.json ile Trick'siz zamanlayıcı, aynı imajda (tek kapsayıcı, bütün koşular).
    loop = ("for d in /raw/run_*; do build/satood_run --params $d/params.json --out $d/host_telemetry.csv "
            "--labels --events $d/host_events.json || exit 1; done")
    subprocess.run(backend._docker(loop), check=True)

    cols = [*CHANNEL_NAMES, *LABEL_COLUMNS]
    eclipse_starts = 0
    for entry in plan:
        rid, d = entry["run_id"], RAW / entry["run_id"]
        params = json.loads((d / "params.json").read_text(encoding="utf-8"))
        trick = convert.read_raw_csv(d / "log_telemetry.csv")
        host = convert.read_raw_csv(d / "host_telemetry.csv")
        if list(trick.columns) != ["t", *cols] or len(trick) != len(host) or len(trick) != entry["duration_s"] + 1:
            errors.append(f"{rid}: sütunlar ya da satır sayısı uyuşmuyor (Trick {len(trick)}, Spacecraft {len(host)})")
            continue
        diff = np.abs(trick[cols].to_numpy() - host[cols].to_numpy())
        if diff.max() != 0.0:
            row, col = np.unravel_index(np.argmax(diff), diff.shape)
            errors.append(f"{rid}: Trick ile Spacecraft aynı params.json'dan farklı koşu üretti: en büyük fark "
                          f"{diff.max():.3e} ({cols[col]}, t = {row} s) — campaign_params.py ↔ run_params.hh")
        if json.loads((d / "events.json").read_text()) != json.loads((d / "host_events.json").read_text()):
            errors.append(f"{rid}: olay listeleri farklı")
        # Başlangıç durumu: t = 0 sıcaklıkları (sensör gürültüsü payıyla) ve SoC tahmini.
        initial = params["initial"]
        temp_gap = np.abs(trick.loc[0, NODES].to_numpy() - (np.array(initial["temp_k"]) - 273.15)).max()
        if temp_gap > 1.5:
            errors.append(f"{rid}: t = 0 sıcaklıkları params.initial'dan {temp_gap:.2f} K uzak (uygulanmamış)")
        if abs(trick.loc[0, "eps.batt_soc_est"] - initial["soc"]) > 1e-9:
            errors.append(f"{rid}: t = 0 SoC tahmini params.initial.soc değil")
        eclipse_starts += int(trick.loc[0, "adcs.sun_valid"] == 0)
        if trick.loc[:30, "adcs.att_err"].max() > 3.0:
            errors.append(f"{rid}: koşu yönelim çözümü olmadan başladı (kestirici durumu aktarılmamış)")
        # T23 sözleşmesi (dizinde yalnız sözleşme dosyaları kalsın diye host_* dosyaları geçici olarak görülmez:
        # dönüştürücü yalnız kendi adlarını okur).
        problems = convert.check_run(convert.read_raw_run(d))
        if problems:
            errors.append(f"{rid}: dönüştürücü reddediyor: {problems[0]}")

    again = run_campaign(recipe, RAW, backend, jobs=4, report=lambda line: None)
    if again.done != 0 or again.skipped != len(plan):
        errors.append(f"ikinci çağrı {again.done} koşuyu yeniden üretti (beklenen 0; atlanan {again.skipped})")

    if errors:
        print("KAMPANYA DUMAN TESTİ BAŞARISIZ:\n  - " + "\n  - ".join(errors))
        sys.exit(1)
    families = sorted({f["family"] for e in plan for f in e["faults"]})
    print(f"kampanya duman testi: TAMAM ({len(plan)} koşu, {len(families)} aile; Trick ↔ Spacecraft bit-aynı, "
          f"{eclipse_starts} koşu tutulmada başladı, dönüştürücü denetimleri temiz, devam çalışıyor)")


if __name__ == "__main__":
    main()
