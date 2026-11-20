#!/usr/bin/env python3
"""faults.json -> satood_run argümanları (satır başına bir argüman). reference_run.sh kullanır.

Aynı dosyayı Trick girdi dosyası Modified_data/fault_specs.py ile okur; iki koşu aynı arıza listesinden kurulur.
"""
import json
import sys

for i, f in enumerate(json.load(open(sys.argv[1], encoding="utf-8"))):
    if int(f.get("fault_id", i)) != i:
        sys.exit("fault_args.py: satood_run kimlikleri sırayla verir; fault_id listedeki sırayla aynı olmalı")
    p = [float(v) for v in f.get("p", [])]
    fields = [f["family"], f["target"], repr(float(f["t_onset"])), repr(float(f.get("t_end", -1.0))),
              repr(float(f.get("severity", 0.0))), f.get("profile", "step"), *[repr(v) for v in p]]
    print("--fault")
    print(",".join(fields))
