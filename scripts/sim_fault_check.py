#!/usr/bin/env python3
"""Arızalı Trick koşusunun denetimi — `make run-fault` sonunda otomatik çalışır (T20).

`sim/RUN_fault` sekiz arızayı tek koşuda uygular (altı sensör ailesi + iki bileşen arızası). Kontroller:
  1. Trick ↔ Trick'siz zamanlayıcı: aynı arıza listesiyle koşan `satood_run` ile 50 kanal ve 5 etiket sütunu
     her satırda bit-aynı. S_define'daki enjektör job'ları (P20, P50, P80) ile `Spacecraft` ayrışırsa burada çıkar.
  2. Etiketler arıza listesiyle tutarlı: her satırda etkin arızalardan en erken başlayan; aralık yarı açık
     [t_onset, t_end); hiçbiri etkin değilken nötr.
  3. Olay listesi: Trick'in yazdığı `events.json` ile `satood_run`'ınki bayt düzeyinde aynı ve girdiyle tutarlı.
  4. İlk arızadan önceki satırlar aynı tohumlu arızasız koşuyla bit-aynı (enjektörün varlığı bir şey değiştirmez);
     ilk arızanın başladığı satırda yalnız onun hedef kanalı farklı.
Ailelerin tek tek etkisi burada sınanmaz: arızalar üst üste bindiği için ilkinden sonra her kanal zaten değişir.
O iş `tests/cpp/test_fault_injector.cc`'nin (aile başına birim ve karşı-olgusal testler). Geçersiz arıza kaydının
Trick'i başlangıçta durdurduğunu `make run-fault` ayrıca dener (`sim/RUN_fault_invalid`).
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np
import pandas as pd

from satood.schema_gen import (
    CHANNEL_INDEX,
    CHANNEL_NAMES,
    COMPONENT_TARGETS,
    FAULT_FAMILIES,
    FAULT_LAYERS,
    LABEL_COLUMNS,
)

RUN = Path(__file__).resolve().parents[1] / "sim/RUN_fault"


def expected_labels(faults: list[dict], t: np.ndarray) -> pd.DataFrame:
    """Her satır için beklenen etiket: etkin arızalardan en erken başlayan (eşitlikte listede önce gelen)."""
    out = pd.DataFrame({"fault_active": 0, "fault_id": -1, "fault_family": 0, "fault_target": -1,
                        "fault_severity": 0.0}, index=range(len(t)))
    order = sorted(range(len(faults)), key=lambda i: (faults[i]["t_onset"], i), reverse=True)
    for i in order:  # en geç başlayandan en erkene: sonuncu yazan en erken başlayan olur
        f = faults[i]
        end = f.get("t_end", -1)
        m = (t >= f["t_onset"]) & ((end < 0) | (t < end))
        target = CHANNEL_INDEX[f["target"]] if FAULT_LAYERS[f["family"]] == "sensor" else COMPONENT_TARGETS[f["target"]]
        out.loc[m, LABEL_COLUMNS] = [1, f.get("fault_id", i), FAULT_FAMILIES[f["family"]], target, f["severity"]]
    return out


def main() -> None:
    errors: list[str] = []
    faults = json.loads((RUN / "faults.json").read_text(encoding="utf-8"))
    tl = pd.read_csv(RUN / "log_telemetry.csv")
    tl.columns = [c.split(" {")[0] for c in tl.columns]
    host = pd.read_csv(RUN / "host_telemetry.csv")
    nominal = pd.read_csv(RUN / "host_nominal.csv")
    t = tl["sys.exec.out.time"].to_numpy()
    cols = [*CHANNEL_NAMES, *LABEL_COLUMNS]
    if list(tl.columns) != ["sys.exec.out.time", *cols]:
        errors.append("Trick telemetri sütunları şemayla uyuşmuyor (make codegen?)")
    if len(tl) != len(host) or len(tl) != len(nominal):
        errors.append(f"satır sayıları farklı: Trick {len(tl)}, Spacecraft {len(host)}, arızasız {len(nominal)}")
        print("ARIZALI KOŞU DENETİMİ BAŞARISIZ:\n  - " + "\n  - ".join(errors))
        sys.exit(1)

    # 1. Trick <-> Spacecraft, arıza altında.
    diff = np.abs(tl[cols].to_numpy(dtype=float) - host[cols].to_numpy(dtype=float))
    if diff.max() != 0.0:
        row, col = np.unravel_index(np.argmax(diff), diff.shape)
        errors.append(f"Trick ile Spacecraft zamanlayıcısı arıza altında ayrıştı: en büyük fark {diff.max():.3e} "
                      f"({cols[col]}, t = {t[row]:.0f} s)")

    # 2. Etiketler.
    want = expected_labels(faults, t)
    got = tl[LABEL_COLUMNS].reset_index(drop=True)
    bad = (got.to_numpy(dtype=float) != want.to_numpy(dtype=float)).any(axis=1)
    if bad.any():
        k = int(np.argmax(bad))
        errors.append(f"etiket {int(bad.sum())} satırda beklenenden farklı; ilki t = {t[k]:.0f} s: "
                      f"{got.iloc[k].tolist()} (beklenen {want.iloc[k].tolist()})")

    # 3. Olay listesi.
    ev_trick, ev_host = (RUN / "events.json").read_bytes(), (RUN / "host_events.json").read_bytes()
    if ev_trick != ev_host:
        errors.append("events.json: Trick ile satood_run farklı yazdı")
    events = json.loads(ev_trick)
    if len(events) != len(faults):
        errors.append(f"events.json {len(events)} olay içeriyor, girdi {len(faults)} arıza")
    for f, e in zip(faults, events, strict=False):  # uzunluk farkı yukarıda raporlandı
        end = f.get("t_end", -1)
        want_end = t[-1] if end < 0 or end > t[-1] else end
        same = (e["family"] == f["family"] and e["target"] == f["target"] and e["t_onset"] == f["t_onset"]
                and e["t_end"] == want_end and e["severity"] == f["severity"]
                and e["family_code"] == FAULT_FAMILIES[f["family"]] and e["profile"] == f.get("profile", "step"))
        if not same:
            errors.append(f"events.json girdiyle tutarsız: {e}")

    # 4. İlk arızadan önce: arızasız koşu.
    first = min(f["t_onset"] for f in faults)
    before = t < first
    if not (tl.loc[before, CHANNEL_NAMES].to_numpy() == nominal.loc[before, CHANNEL_NAMES].to_numpy()).all():
        errors.append(f"ilk arızadan (t = {first} s) önceki satırlar arızasız koşuyla aynı değil")

    onset = tl.loc[t == first, CHANNEL_NAMES].to_numpy()[0] != nominal.loc[t == first, CHANNEL_NAMES].to_numpy()[0]
    first_fault = min(faults, key=lambda f: f["t_onset"])
    changed = [n for n, d in zip(CHANNEL_NAMES, onset, strict=True) if d]
    if FAULT_LAYERS[first_fault["family"]] == "sensor" and changed != [first_fault["target"]]:
        errors.append(f"ilk arızanın başladığı satırda (t = {first} s) değişen kanallar {changed}; "
                      f"beklenen yalnız {first_fault['target']}")

    if errors:
        print("ARIZALI KOŞU DENETİMİ BAŞARISIZ:\n  - " + "\n  - ".join(errors))
        sys.exit(1)
    active = int(tl["fault_active"].sum())
    print(f"arızalı koşu denetimi OK — {len(faults)} arıza, {len(t)} kayıt, etiketli satır {active}\n"
          f"  Trick = Spacecraft zamanlayıcısı: 50 kanal + 5 etiket, her satır bit-aynı; events.json aynı\n"
          f"  ilk arızadan önce (t < {first} s) arızasız koşuyla bit-aynı; t = {first} s satırında yalnız "
          f"{first_fault['target']} farklı")


if __name__ == "__main__":
    main()
