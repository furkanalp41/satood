"""Kampanya reçetesi (YAML) → deterministik koşu listesi (DS-01, T22). Ayrıntı: docs/notes/CAMPAIGN.md.

    recipe = load_recipe("configs/campaign/small.yaml")
    plan = make_plan(recipe)          # her öğe bir koşunun params.json'ı (başlangıç durumu ve sürüm bilgisi hariç)

Plan saf Python'dur: simülatörü çağırmaz, her makinede aynı çıkar. Başlangıç durumu (`initial`) ön koşudan gelir ve
koşucu (runner.py) ekler. Rastgelelik yalnız `numpy.random.Generator.random()` çekişlerinden türetilir (dağılım
yöntemleri sürümler arasında değişebilir; düz [0, 1) çekişi kararlıdır).

Reçetenin rastgelelediği her şey koşunun params.json'ına yazılır: tohum, LTAN (β), yörünge fazı, görev takvimi, arıza.
"""

from __future__ import annotations

import hashlib
import json
import math
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import yaml

from satood.campaign import geometry
from satood.schema_gen import CHANNEL_INDEX, CHANNELS, FAULT_FAMILIES, FAULT_LAYERS, FAULT_TARGETS

PLANNER_VERSION = 1  # örnekleme kuralı değişirse artar (reçete hash'ine girer)
REPO = Path(__file__).resolve().parents[3]
FAULTS_YAML = REPO / "configs" / "faults.yaml"
MAX_WINDOWS = 64  # sim/models/payload/include/Payload.hh PAYLOAD_MAX_WINDOWS

# Takvim yerleşimi (s). Yörünge öğlesi = uydunun güneşe en yakın olduğu nokta; görüntüleme oraya, yer istasyonu
# geçişleri yörüngenin kalanına yerleşir.
IMAGING_ZONE_S = 1200.0  # görüntüleme merkezleri öğleden en çok bu kadar uzak (β = 0'da güneşli yay ±1765 s)
IMAGING_GUARD_S = 150.0  # iki görüntüleme penceresi arasında dönüş payı (FSW pencereden 90 s önce nadire döner)
PASS_GUARD_S = 350.0  # geçiş bölgesi ile görüntüleme bölgesi arasındaki boşluk
PASS_EDGE_S = 30.0
ORBIT_JITTER_S = 60.0  # aynı koşuda yörüngeden yörüngeye pencere kayması (±)
PREROLL_QUIET_S = 600.0  # ön koşunun başında pencere yok: kestirici önce yönelim bulur (soğuk başlangıç)

_RECIPE_KEYS = {"name", "seed", "duration_s", "preroll_orbits", "epoch", "orbit", "schedules", "regimes", "blocks",
                "families"}


@dataclass(frozen=True)
class Recipe:
    name: str
    seed: int
    duration_s: int
    preroll_orbits: int
    epoch: tuple
    altitude_m: float
    inclination_deg: float
    schedules: dict
    regimes: dict
    blocks: tuple
    families: tuple
    faults: dict  # configs/faults.yaml içeriği (aile aralıkları, hedef grupları, zamanlama)
    hash: str

    @property
    def epoch_jd(self) -> float:
        return geometry.julian_date(*self.epoch)

    @property
    def n_runs(self) -> int:
        return sum(b["nominal"] + b["faulty_per_family"] * len(self.families) for b in self.blocks)


def _need(cond: bool, message: str) -> None:
    if not cond:
        raise ValueError(f"kampanya reçetesi: {message}")


def _keys(obj, allowed: set, where: str) -> None:
    _need(isinstance(obj, dict), f"{where} bir eşleme olmalı")
    _need(set(obj) <= allowed, f"{where}: bilinmeyen anahtar {sorted(set(obj) - allowed)}")
    _need(set(obj) >= allowed, f"{where}: eksik anahtar {sorted(allowed - set(obj))}")


def _whole(x, where: str, lo: int = 0) -> int:
    _need(isinstance(x, int) and not isinstance(x, bool) and x >= lo, f"{where} ≥ {lo} bir tam sayı olmalı")
    return x


def load_faults(path: Path = FAULTS_YAML) -> dict:
    return yaml.safe_load(Path(path).read_text(encoding="utf-8"))


def parse_recipe(doc: dict, faults: dict | None = None) -> Recipe:
    """Reçeteyi doğrular (bilinmeyen ya da eksik anahtar hata) ve hash'ini hesaplar."""
    faults = faults if faults is not None else load_faults()
    all_families = [f["name"] for f in faults["families"]]
    doc = dict(doc)
    doc.setdefault("families", all_families)
    _keys(doc, _RECIPE_KEYS, "reçete")
    _need(isinstance(doc["name"], str) and doc["name"].strip() != "", "name boş olmayan bir metin olmalı")
    _whole(doc["seed"], "seed")
    duration = _whole(doc["duration_s"], "duration_s", 1)
    timing = faults["timing"]
    onset_hi = duration + timing["onset_s"][1]
    _need(onset_hi > timing["onset_s"][0],
          f"duration_s = {duration} arıza başlangıcına yer bırakmıyor (faults.yaml timing.onset_s {timing['onset_s']})")
    _whole(doc["preroll_orbits"], "preroll_orbits", 1)
    _need(isinstance(doc["epoch"], list) and len(doc["epoch"]) == 6, "epoch [yıl, ay, gün, saat, dakika, saniye]")
    _keys(doc["orbit"], {"altitude_m", "inclination_deg"}, "orbit")
    _need(isinstance(doc["schedules"], dict) and doc["schedules"], "schedules boş olamaz")
    period = geometry.period_s(float(doc["orbit"]["altitude_m"]))
    for name, s in doc["schedules"].items():
        _keys(s, {"imaging_per_orbit", "imaging_s", "passes_per_orbit", "pass_s"}, f"schedules.{name}")
        for key in s:
            _whole(s[key], f"schedules.{name}.{key}")
        if s["imaging_per_orbit"]:
            room = 2.0 * IMAGING_ZONE_S / s["imaging_per_orbit"] - (s["imaging_s"] + 2.0 * IMAGING_GUARD_S)
            _need(s["imaging_s"] >= 1 and room >= 0.0,
                  f"schedules.{name}: görüntüleme pencereleri öğle bölgesine sığmıyor")
        if s["passes_per_orbit"]:
            zone = period - 2.0 * (IMAGING_ZONE_S + PASS_GUARD_S)
            room = zone / s["passes_per_orbit"] - (s["pass_s"] + 2.0 * PASS_EDGE_S)
            _need(s["pass_s"] >= 1 and room >= 0.0, f"schedules.{name}: geçişler yörüngenin kalanına sığmıyor")
        most = (doc["preroll_orbits"] + 2) * max(s["imaging_per_orbit"], s["passes_per_orbit"])
        _need(most <= MAX_WINDOWS, f"schedules.{name}: ön koşuda {most} pencere, simülatör sınırı {MAX_WINDOWS}")
    _need(isinstance(doc["regimes"], dict) and doc["regimes"], "regimes boş olamaz")
    lo_b, hi_b = geometry.beta_range_deg(float(doc["orbit"]["inclination_deg"]), geometry.julian_date(*doc["epoch"]))
    reach = max(abs(lo_b), abs(hi_b))
    for name, r in doc["regimes"].items():
        _keys(r, {"beta_abs_deg", "schedule"}, f"regimes.{name}")
        b = r["beta_abs_deg"]
        _need(isinstance(b, list) and len(b) == 2 and 0 <= b[0] < b[1], f"regimes.{name}.beta_abs_deg [alt, üst]")
        _need(b[1] <= reach, f"regimes.{name}: |β| = {b[1]}° bu epoch ve eğimde ulaşılamaz (en çok {reach:.1f}°)")
        _need(r["schedule"] in doc["schedules"], f"regimes.{name}: bilinmeyen takvim {r['schedule']!r}")
    _need(isinstance(doc["blocks"], list) and doc["blocks"], "blocks boş olamaz")
    for k, b in enumerate(doc["blocks"]):
        _keys(b, {"regime", "nominal", "faulty_per_family"}, f"blocks[{k}]")
        _need(b["regime"] in doc["regimes"], f"blocks[{k}]: bilinmeyen rejim {b['regime']!r}")
        _whole(b["nominal"], f"blocks[{k}].nominal")
        _whole(b["faulty_per_family"], f"blocks[{k}].faulty_per_family")
    _need(isinstance(doc["families"], list) and set(doc["families"]) <= set(all_families),
          f"families: bilinmeyen aile {sorted(set(doc['families']) - set(all_families))}")
    families = tuple(f for f in all_families if f in doc["families"])  # faults.yaml sırası
    digest = hashlib.sha256(json.dumps({"recipe": doc | {"families": list(families)}, "faults": faults,
                                        "planner_version": PLANNER_VERSION}, sort_keys=True).encode()).hexdigest()
    return Recipe(name=doc["name"], seed=doc["seed"], duration_s=duration, preroll_orbits=doc["preroll_orbits"],
                  epoch=tuple(doc["epoch"]), altitude_m=float(doc["orbit"]["altitude_m"]),
                  inclination_deg=float(doc["orbit"]["inclination_deg"]), schedules=doc["schedules"],
                  regimes=doc["regimes"], blocks=tuple(doc["blocks"]), families=families, faults=faults,
                  hash=digest[:16])


def load_recipe(path: Path, faults: dict | None = None) -> Recipe:
    return parse_recipe(yaml.safe_load(Path(path).read_text(encoding="utf-8")), faults)


# ---------------------------------------------------------------- rastgelelik


class _Draws:
    """[0, 1) çekişleri; her şey bunlardan türetilir (kararlı akış)."""

    def __init__(self, *key: int):
        self._rng = np.random.default_rng(list(key))

    def u(self) -> float:
        return float(self._rng.random())

    def between(self, lo: float, hi: float) -> float:
        return lo + (hi - lo) * self.u()

    def whole(self, lo: float, hi: float) -> float:
        """[lo, hi] aralığında tam saniye."""
        return float(math.floor(self.between(lo, hi + 1.0 - 1e-9)))

    def order(self, n: int) -> list[int]:
        """0 … n−1'in rastgele sırası."""
        keys = [self.u() for _ in range(n)]
        return sorted(range(n), key=keys.__getitem__)


# ---------------------------------------------------------------- arızalar


def sensor_target_groups(faults: dict) -> dict[str, list[str]]:
    groups = faults["sensor_target_groups"]
    for name, channels in groups.items():
        for c in channels:
            if c not in CHANNEL_INDEX or CHANNELS[CHANNEL_INDEX[c]]["kind"] != "sensor":
                raise ValueError(f"faults.yaml sensor_target_groups.{name}: {c} bir sensör kanalı değil")
    return groups


def _balanced(pool: list, n: int, draws: _Draws) -> list:
    """`pool` öğelerini n koşuya eşit dağıtır (fark en çok 1), sırayı karıştırır."""
    start = draws.order(len(pool))
    return [pool[start[k % len(pool)]] for k in draws.order(n)]


def _targets(family: dict, faults: dict, n: int, draws: _Draws) -> list[str]:
    if FAULT_LAYERS[family["name"]] == "component":
        return _balanced(list(family.get("campaign_targets", FAULT_TARGETS[family["name"]])), n, draws)
    # Sensör ailesi: önce hedef grubu eşit (E4 grup × aile ister), sonra grubun kanalları eşit.
    groups = sensor_target_groups(faults)
    per_group = {g: [] for g in groups}
    assigned = _balanced(list(groups), n, draws)
    for g in groups:
        per_group[g] = _balanced(list(groups[g]), assigned.count(g), draws)
    return [per_group[g].pop() for g in assigned]


def plan_faults(family_name: str, n: int, duration_s: int, faults: dict, draws: _Draws) -> list[dict]:
    """Bir ailenin n arızası: hedefler dengeli, şiddet tabakalı (her n'de bir dilime bir koşu), gerisi bağımsız."""
    family = next(f for f in faults["families"] if f["name"] == family_name)
    timing = faults["timing"]
    targets = _targets(family, faults, n, draws)
    strata = draws.order(n)
    signs = _balanced([1.0, -1.0], n, draws) if family.get("signed") else [1.0] * n
    profiles = family["profile"] if FAULT_LAYERS[family_name] == "component" else None
    ramps = _balanced(list(profiles), n, draws) if isinstance(profiles, list) else [profiles] * n
    out = []
    for k in range(n):
        fault = {"fault_id": 0, "family": family_name, "target": targets[k]}
        onset = draws.whole(timing["onset_s"][0], duration_s + timing["onset_s"][1])
        fault["t_onset"] = onset
        fault["t_end"] = -1.0
        if "duration_s" in family:  # süreli aile (stuck, heater_stuck_on): koşudan taşarsa koşu sonuna kadar
            end = onset + draws.whole(*family["duration_s"])
            fault["t_end"] = end if end < duration_s else -1.0
        fault["severity"] = 0.0
        if "severity" in family:
            lo, hi = family["severity"]
            q = (strata[k] + draws.u()) / n
            magnitude = lo * (hi / lo) ** q if family.get("sampling") == "log" else lo + (hi - lo) * q
            fault["severity"] = round(signs[k] * magnitude, 6)
        if ramps[k] is not None:
            fault["profile"] = ramps[k]
            if ramps[k] == "ramp":
                fault["p"] = [draws.whole(*timing["ramp_s"])]
        if "p" in family:  # intermittent: saniye başına isabet olasılığı, log-düzgün
            lo, hi = family["p"]
            fault["p"] = [round(lo * (hi / lo) ** draws.u(), 6)]
        out.append(fault)
    return out


# ---------------------------------------------------------------- takvim


def _slots(zone_lo: float, zone_hi: float, count: int, length: float, edge: float, draws: _Draws) -> list[float]:
    """Bölgeyi `count` eşit dilime böler; her dilimde bir pencere merkezi (koşu başına sabit)."""
    width = (zone_hi - zone_lo) / count
    half = 0.5 * length + edge
    return [draws.between(zone_lo + j * width + half, zone_lo + (j + 1) * width - half) for j in range(count)]


def plan_schedule(rule: dict, period: float, t_noon: float, duration_s: int, preroll_s: int,
                  draws: _Draws) -> tuple[dict, dict]:
    """Koşu ve ön koşu için görüntüleme / geçiş pencereleri.

    `t_noon`: koşu zamanında ilk yörünge öğlesi (s, [0, period)). Dönen ilk sözlük koşu zamanında
    (`[0, duration_s]`), ikincisi ön koşu zamanında (`[0, preroll_s]`, ön koşu t = preroll_s'te koşunun t = 0'ına
    varır). t = 0'ı kesen pencere ikiye bölünür: süreklilik korunur.
    """
    imaging = _slots(-IMAGING_ZONE_S, IMAGING_ZONE_S, rule["imaging_per_orbit"], rule["imaging_s"], IMAGING_GUARD_S,
                     draws) if rule["imaging_per_orbit"] else []
    passes = _slots(IMAGING_ZONE_S + PASS_GUARD_S, period - IMAGING_ZONE_S - PASS_GUARD_S, rule["passes_per_orbit"],
                    rule["pass_s"], PASS_EDGE_S, draws) if rule["passes_per_orbit"] else []
    run = {"imaging": [], "passes": []}
    pre = {"imaging": [], "passes": []}
    first = -int(math.ceil((preroll_s + t_noon) / period)) - 1
    last = int(math.ceil((duration_s - t_noon) / period)) + 1
    for k in range(first, last + 1):
        noon = t_noon + k * period
        for kind, centers, length in (("imaging", imaging, rule["imaging_s"]), ("passes", passes, rule["pass_s"])):
            for c in centers:
                start = float(round(noon + c + draws.between(-ORBIT_JITTER_S, ORBIT_JITTER_S) - 0.5 * length))
                end = start + length
                if start + preroll_s >= PREROLL_QUIET_S and min(end, 0.0) - start >= 1.0:
                    pre[kind].append([start + preroll_s, min(end, 0.0) + preroll_s])
                if min(end, float(duration_s)) - max(start, 0.0) >= 1.0:
                    run[kind].append([max(start, 0.0), min(end, float(duration_s))])
    return run, pre


# ---------------------------------------------------------------- plan


def _orbit(regime: dict, recipe: Recipe, draws: _Draws) -> tuple[float, float, float]:
    """LTAN (saat), işaretli β (derece), başlangıç enlem argümanı (derece)."""
    lo, hi = regime["beta_abs_deg"]
    magnitude = draws.between(lo, hi)
    sign = 1.0 if draws.u() < 0.5 else -1.0
    b_lo, b_hi = geometry.beta_range_deg(recipe.inclination_deg, recipe.epoch_jd)
    if not b_lo <= sign * magnitude <= b_hi:  # güneşin dik açıklığı: uç |β| yalnız bir işarette ulaşılır
        sign = -sign
    ltan = round(geometry.ltan_for_beta(sign * magnitude, recipe.inclination_deg, recipe.epoch_jd), 6)
    return ltan, geometry.beta_deg(ltan, recipe.inclination_deg, recipe.epoch_jd), round(draws.between(0.0, 360.0), 6)


def make_plan(recipe: Recipe) -> list[dict]:
    """Reçetenin bütün koşuları, `run_00000`'dan başlayarak. Aynı reçete + aynı faults.yaml → aynı liste."""
    period = geometry.period_s(recipe.altitude_m)
    plan = []
    for b, block in enumerate(recipe.blocks):
        regime = recipe.regimes[block["regime"]]
        jobs = [None] * block["nominal"]
        for family in recipe.families:
            jobs += plan_faults(family, block["faulty_per_family"], recipe.duration_s, recipe.faults,
                                _Draws(recipe.seed, 1, b, FAULT_FAMILIES[family]))
        for fault in jobs:
            index = len(plan)
            draws = _Draws(recipe.seed, 0, index)
            ltan, beta, arg_lat0 = _orbit(regime, recipe, draws)
            noon = geometry.noon_arg_lat_deg(ltan, recipe.inclination_deg, recipe.epoch_jd)
            t_noon = ((noon - arg_lat0) % 360.0) / 360.0 * period
            # Ön koşu yörünge öğlesinde başlar (tam yörüngeler + öğleden koşu başına kadar geçen süre): güneş
            # görünürken açılan kestirici ilk dakikada yönelim bulur; tutulmada başlasaydı güneş doğana kadar
            # yönelim çözümü olmaz, uçuş yazılımı SAFE'e girerdi.
            preroll_s = int(round((recipe.preroll_orbits + 1) * period - t_noon))
            run_windows, pre_windows = plan_schedule(recipe.schedules[regime["schedule"]], period, t_noon,
                                                     recipe.duration_s, preroll_s, draws)
            plan.append({
                "run_id": f"run_{index:05d}",
                "seed": recipe.seed + index,
                "duration_s": recipe.duration_s,
                "kind": "faulty" if fault else "nominal",
                "regime": block["regime"],
                "schedule": regime["schedule"],
                "campaign": {"name": recipe.name, "hash": recipe.hash, "planner_version": PLANNER_VERSION},
                "epoch_jd": recipe.epoch_jd,
                "ltan_hours": ltan,
                "beta_deg": abs(beta),
                "beta_signed_deg": beta,
                "orbit": {"altitude_m": recipe.altitude_m, "inclination_deg": recipe.inclination_deg,
                          "arg_lat0_deg": arg_lat0},
                "payload": run_windows,
                "preroll": {"orbits": recipe.preroll_orbits, "duration_s": preroll_s, "period_s": period,
                            **pre_windows},
                "faults": [fault] if fault else [],
            })
    return plan


def plan_digest(plan: list[dict]) -> str:
    """Planın özeti: aynı reçete her yerde aynı özeti vermeli (DS-01)."""
    return hashlib.sha256(json.dumps(plan, sort_keys=True).encode()).hexdigest()
