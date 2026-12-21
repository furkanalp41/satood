#!/usr/bin/env python3
"""configs/channels.yaml + configs/faults.yaml -> üretilmiş C++ / Python / Trick DR dosyaları (ADR-002).

    python3 scripts/gen_channels.py           # dosyaları yaz
    python3 scripts/gen_channels.py --check   # CI: üretilmiş dosyalar güncel mi?
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
BANNER = "ÜRETİLMİŞ DOSYA — elle düzenlemeyin. Kaynak: configs/channels.yaml, configs/faults.yaml (make codegen)"
# Trick ICG PURPOSE alanında iç içe parantez ve ASCII dışı karakterden kaçınmak için ayrı C++ bannerı
CPP_BANNER = "GENERATED FILE - do not edit. Source: configs/channels.yaml, configs/faults.yaml via make codegen"
KINDS = ("sensor", "state", "cmd", "flag")
LAYERS = ("none", "sensor", "component")
COMPONENT_ID_BASE = 100  # bileşen hedef kimlikleri buradan başlar: fault_target tek başına hedefi tanımlar


def ident(name: str) -> str:
    return re.sub(r"[^A-Za-z0-9]", "_", name).upper()


def load() -> tuple[dict, dict]:
    ch = yaml.safe_load((ROOT / "configs/channels.yaml").read_text(encoding="utf-8"))
    fa = yaml.safe_load((ROOT / "configs/faults.yaml").read_text(encoding="utf-8"))
    names = [c["name"] for c in ch["channels"]]
    if len(set(names)) != len(names):
        sys.exit("channels.yaml: yinelenen kanal adı")
    for c in ch["channels"]:
        if c["kind"] not in KINDS:
            sys.exit(f"channels.yaml: {c['name']} bilinmeyen kind={c['kind']}")
        lo, hi = c["range"]
        if not lo < hi:
            sys.exit(f"channels.yaml: {c['name']} range sırası hatalı")
        if c["kind"] == "sensor" and not c["sigma_ref"] > 0:
            sys.exit(f"channels.yaml: sensör {c['name']} için sigma_ref > 0 olmalı")
    codes = [f["code"] for f in fa["families"]]
    if codes != list(range(1, len(codes) + 1)):
        sys.exit("faults.yaml: family code'ları 1..N ardışık olmalı")
    sensors = {c["name"] for c in ch["channels"] if c["kind"] == "sensor"}
    for group, members in fa["sensor_target_groups"].items():
        bad = set(members) - sensors
        if bad:
            sys.exit(f"faults.yaml: {group} içinde sensör olmayan kanal(lar): {sorted(bad)}")
    # Bileşen aileleri hedeflerini kendileri listeler; sıra = ComponentId sırası (ekleme yalnız sona).
    seen: set[str] = set()
    for f in fa["families"]:
        if f["layer"] not in LAYERS[1:]:
            sys.exit(f"faults.yaml: {f['name']} bilinmeyen layer={f['layer']}")
        targets = f.get("targets", [])
        if (f["layer"] == "component") != bool(targets):
            sys.exit(f"faults.yaml: {f['name']}: bileşen ailesi 'targets' listeler, sensör ailesi listelemez")
        if seen & set(targets) or len(set(targets)) != len(targets):
            sys.exit(f"faults.yaml: {f['name']}: yinelenen bileşen hedefi")
        seen |= set(targets)
        # campaign_targets: kampanyanın (T22) örneklediği alt küme; hedef listesi ComponentId sırasını taşır, değişmez.
        if "campaign_targets" in f and not (f["campaign_targets"] and set(f["campaign_targets"]) <= set(targets)):
            sys.exit(f"faults.yaml: {f['name']}: campaign_targets, targets'ın boş olmayan bir alt kümesi olmalı")
    units = {c["unit"] for c in ch["channels"]}
    unknown = set(fa.get("scale_reference_by_unit", {})) - units
    if unknown:
        sys.exit(f"faults.yaml: scale_reference_by_unit içinde kanallarda olmayan birim(ler): {sorted(unknown)}")
    return ch, fa


def component_targets(fa: dict) -> list[tuple[str, int]]:
    """Bileşen hedefleri (ad, ComponentId), faults.yaml'daki sırayla."""
    names = [t for f in fa["families"] for t in f.get("targets", [])]
    return [(n, COMPONENT_ID_BASE + i) for i, n in enumerate(names)]


def scale_reference(ch: dict, fa: dict) -> list[float]:
    by_unit = fa.get("scale_reference_by_unit", {})
    return [float(by_unit.get(c["unit"], 0.0)) for c in ch["channels"]]


def gen_enum_header(ch: dict, fa: dict) -> str:
    lines = [
        "/********************************* TRICK HEADER *******************************",
        "PURPOSE: (Telemetry channel ids and fault families. " + CPP_BANNER + ")",
        "*******************************************************************************/",
        "#ifndef SATOOD_CHANNELS_GEN_HH",
        "#define SATOOD_CHANNELS_GEN_HH",
        "",
        "enum ChannelId {",
    ]
    lines += [f"    CH_{ident(c['name'])} = {i}," for i, c in enumerate(ch["channels"])]
    lines += [f"    CH_COUNT = {len(ch['channels'])}", "};", "", "enum FaultFamily {", "    FF_NONE = 0,"]
    lines += [f"    FF_{ident(f['name'])} = {f['code']}," for f in fa["families"]]
    lines += [f"    FF_COUNT = {len(fa['families']) + 1}", "};", ""]
    comps = component_targets(fa)
    lines += [
        "// Targets of the component-layer fault families. Sensor-layer families target a ChannelId (0 ... CH_COUNT"
        " - 1),",
        f"// so a fault_target label identifies its target on its own: below {COMPONENT_ID_BASE} a channel, from "
        f"{COMPONENT_ID_BASE} a component.",
        "enum ComponentId {",
    ]
    lines += [f"    CT_{ident(n)} = {i}," for n, i in comps]
    lines += [f"    CT_END = {COMPONENT_ID_BASE + len(comps)}", "};", "", "#endif", ""]
    return "\n".join(lines)


def gen_meta_header(ch: dict, fa: dict) -> str:
    kind_idx = {k: i for i, k in enumerate(KINDS)}
    refs = scale_reference(ch, fa)
    rows = [
        f'    {{"{c["name"]}", "{c["unit"]}", {kind_idx[c["kind"]]}, {float(c["range"][0])!r}, '
        f'{float(c["range"][1])!r}, {float(c["sigma_ref"])!r}, {refs[i]!r}}},'
        for i, c in enumerate(ch["channels"])
    ]
    comps = component_targets(fa)
    first = {}
    for f in fa["families"]:
        targets = f.get("targets", [])
        first[f["name"]] = (dict(comps)[targets[0]], len(targets)) if targets else (-1, 0)
    fam_rows = ['    {"none", LAYER_NONE, -1, 0},'] + [
        f'    {{"{f["name"]}", LAYER_{f["layer"].upper()}, {first[f["name"]][0]}, {first[f["name"]][1]}}},'
        for f in fa["families"]
    ]
    return "\n".join(
        [
            "/********************************* TRICK HEADER *******************************",
            "PURPOSE: (Channel metadata. " + CPP_BANNER + ")",
            "ICG: (No)",
            "*******************************************************************************/",
            "#ifndef SATOOD_CHANNELS_META_GEN_HH",
            "#define SATOOD_CHANNELS_META_GEN_HH",
            "",
            '#include "telemetry/include/channels_gen.hh"',
            "",
            "namespace satood {",
            "",
            "enum ChannelKind { KIND_SENSOR = 0, KIND_STATE = 1, KIND_CMD = 2, KIND_FLAG = 3 };",
            "",
            "struct ChannelMeta {",
            "    const char* name;",
            "    const char* unit;",
            "    int kind;",
            "    double range_lo;",
            "    double range_hi;",
            "    double sigma_ref;",
            "    double scale_ref;  // calibration point of the scale fault family (configs/faults.yaml)",
            "};",
            "",
            "inline constexpr ChannelMeta kChannelMeta[CH_COUNT] = {",
            *rows,
            "};",
            "",
            "enum FaultLayer { LAYER_NONE = 0, LAYER_SENSOR = 1, LAYER_COMPONENT = 2 };",
            "",
            "// Component families list their targets: target_first ... target_first + target_count - 1 (ComponentId).",
            "// Sensor families take any sensor channel: target_first = -1.",
            "struct FaultFamilyMeta {",
            "    const char* name;",
            "    int layer;",
            "    int target_first;",
            "    int target_count;",
            "};",
            "",
            "inline constexpr FaultFamilyMeta kFaultFamilyMeta[FF_COUNT] = {",
            *fam_rows,
            "};",
            "",
            "// kComponentName[id - kComponentFirst]. (The enum itself has no CT_FIRST: two enumerators with the same",
            "// value would be ambiguous in Trick's enum tables.)",
            f"inline constexpr int kComponentFirst = {COMPONENT_ID_BASE};",
            "inline constexpr const char* kComponentName[CT_END - kComponentFirst] = {",
            *[f'    "{n}",' for n, _ in comps],
            "};",
            "",
            "}  // namespace satood",
            "",
            "#endif",
            "",
        ]
    )


def gen_python(ch: dict, fa: dict) -> str:
    chans = [
        {k: c[k] for k in ("name", "unit", "kind", "sigma_ref")} | {"range": tuple(c["range"])}
        for c in ch["channels"]
    ]
    fams = {f["name"]: f["code"] for f in fa["families"]}
    refs = scale_reference(ch, fa)
    scale_nonzero = {c["name"]: refs[i] for i, c in enumerate(ch["channels"]) if refs[i] != 0.0}
    return "\n".join(
        [
            f'"""{BANNER}"""',
            "",
            f"SCHEMA_VERSION = {ch['version']}",
            f"RATE_HZ = {float(ch['rate_hz'])!r}",
            "",
            f"CHANNELS = {chans!r}",
            "",
            "CHANNEL_NAMES = [c['name'] for c in CHANNELS]",
            "CHANNEL_INDEX = {n: i for i, n in enumerate(CHANNEL_NAMES)}",
            "",
            f"LABEL_COLUMNS = {[lbl['name'] for lbl in ch['labels']]!r}",
            f"LABEL_DTYPES = { {lbl['name']: lbl['dtype'] for lbl in ch['labels']}!r}",
            "",
            f"FAULTS_VERSION = {fa['version']}",
            f"FAULT_FAMILIES = {fams!r}",
            f"FAULT_LAYERS = { {f['name']: f['layer'] for f in fa['families']}!r}",
            "",
            "# Bileşen ailelerinin hedefleri: fault_target etiketi kanal indeksi (sensör) ya da bu kimliklerden biri.",
            f"COMPONENT_TARGETS = {dict(component_targets(fa))!r}",
            f"FAULT_TARGETS = { {f['name']: list(f['targets']) for f in fa['families'] if f.get('targets')}!r}",
            "",
            "# scale ailesinin kalibrasyon noktası (y' = y + s·(y − y_ref)); yalnız sıfırdan farklı olanlar.",
            f"SCALE_REFERENCE = {scale_nonzero!r}",
            "",
        ]
    )


def gen_dr(ch: dict) -> str:
    lines = [
        f"# {BANNER}",
        "# input.py içinde: exec(open('Modified_data/telemetry_dr.py', encoding='utf-8').read())",
        'drg = trick.DRAscii("telemetry")',
        "drg.set_freq(trick.DR_Always)",
        f"drg.set_cycle({1.0 / float(ch['rate_hz'])!r})",
    ]
    lines += [f'drg.add_variable("tlm.bus.value[{i}]", "{c["name"]}")' for i, c in enumerate(ch["channels"])]
    lines += [f'drg.add_variable("tlm.bus.{lbl["name"]}", "{lbl["name"]}")' for lbl in ch["labels"]]
    lines += ["trick.add_data_record_group(drg, trick.DR_Buffer)", ""]
    return "\n".join(lines)


def gen_fault_ids(ch: dict, fa: dict) -> str:
    """Trick girdi dosyaları için ad -> kimlik tabloları (sim/Modified_data/fault_specs.py kullanır).

    Girdi dosyası Trick'in gömülü Python'unda koşar; orada `satood` paketi yoktur, bu yüzden tablo ayrı üretilir.
    """
    targets = {c["name"]: i for i, c in enumerate(ch["channels"]) if c["kind"] == "sensor"}
    targets |= dict(component_targets(fa))
    return "\n".join(
        [
            f"# {BANNER}",
            f"FAULT_FAMILY_CODE = { {f['name']: f['code'] for f in fa['families']}!r}",
            f"FAULT_TARGET_ID = {targets!r}",
            "",
        ]
    )


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    ch, fa = load()
    outputs = {
        ROOT / "sim/models/telemetry/include/channels_gen.hh": gen_enum_header(ch, fa),
        ROOT / "sim/models/telemetry/include/channels_meta_gen.hh": gen_meta_header(ch, fa),
        ROOT / "python/satood/schema_gen.py": gen_python(ch, fa),
        ROOT / "sim/Modified_data/telemetry_dr.py": gen_dr(ch),
        ROOT / "sim/Modified_data/fault_ids_gen.py": gen_fault_ids(ch, fa),
    }
    stale = []
    for path, text in outputs.items():
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                stale.append(path.relative_to(ROOT))
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
            print(f"yazıldı: {path.relative_to(ROOT)}")
    if stale:
        sys.exit(f"Üretilmiş dosyalar güncel değil, `make codegen` çalıştırın: {[str(s) for s in stale]}")


if __name__ == "__main__":
    main()
