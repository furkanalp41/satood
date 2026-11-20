# Arıza listesini FaultInjector'a yazar (T20). Trick girdi dosyasında kullanılır:
#
#     FAULT_SPECS = [{"family": "bias", "target": "adcs.gyro_x", "t_onset": 1500, "t_end": 2100, "severity": 6}, ...]
#     exec(open("Modified_data/fault_specs.py", encoding="utf-8").read())
#
# Alanlar events.json ile aynıdır: fault_id (yoksa sıra numarası), family ve target (configs/faults.yaml ve
# configs/channels.yaml adları), t_onset, t_end (yoksa ya da negatifse koşu sonuna kadar), severity, profile
# ("step" | "ramp"), p (en çok 4 sayı: intermittent için p[0] = saniye başına olasılık, rampa için p[0] = süre).
# Geçersiz bir kayıt simülasyonu başlangıçta durdurur (S_define: FaultsSimObject.start).
exec(open("Modified_data/fault_ids_gen.py", encoding="utf-8").read())

_profiles = {"step": 0, "ramp": 1}
if len(FAULT_SPECS) > 8:
    raise ValueError("koşu başına en çok 8 arıza (FAULT_MAX_SPECS)")
for _i, _f in enumerate(FAULT_SPECS):
    fi.inj.specs[_i].id = int(_f.get("fault_id", _i))
    fi.inj.specs[_i].family = FAULT_FAMILY_CODE[_f["family"]]
    fi.inj.specs[_i].target = FAULT_TARGET_ID[_f["target"]]
    fi.inj.specs[_i].t_onset = float(_f["t_onset"])
    fi.inj.specs[_i].t_end = float(_f.get("t_end", -1.0))
    fi.inj.specs[_i].severity = float(_f.get("severity", 0.0))
    fi.inj.specs[_i].profile = _profiles[_f.get("profile", "step")]
    for _k, _v in enumerate(_f.get("p", [])):
        fi.inj.specs[_i].p[_k] = float(_v)
fi.inj.n_specs = len(FAULT_SPECS)
