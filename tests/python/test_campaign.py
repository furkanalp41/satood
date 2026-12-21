"""T22: kampanya reçetesi → deterministik plan (DS-01) ve paralel / kaldığı yerden devam eden koşucu (DS-02).

Plan testleri saf Python'dur. Koşucu testleri Trick'siz zamanlayıcıyı (`build/cpp/satood_run`, `make test-cpp`)
koşturur; ikili yoksa atlanır. Trick arka ucu `make run-campaign` ile sınanır (Docker)."""

import copy
import json
import math
import shutil
import subprocess
from collections import Counter
from pathlib import Path

import numpy as np
import pandas as pd
import pytest

from satood.campaign import (
    HostBackend,
    load_recipe,
    make_plan,
    parse_recipe,
    plan_digest,
    run_campaign,
    runner,
    status,
)
from satood.campaign import geometry as geo
from satood.campaign import plan as planner
from satood.campaign.__main__ import main
from satood.io import convert
from satood.schema_gen import CHANNEL_INDEX, CHANNELS, FAULT_FAMILIES, FAULT_LAYERS, FAULT_TARGETS

REPO = Path(__file__).resolve().parents[2]
RECIPES = REPO / "configs" / "campaign"
FAULTS = planner.load_faults()
FAMILY = {f["name"]: f for f in FAULTS["families"]}
JD = geo.julian_date(2027, 1, 1)

needs_sim = pytest.mark.skipif(not runner.HOST_BINARY.exists(), reason="build/cpp/satood_run yok (make test-cpp)")


def recipe_doc(**changes) -> dict:
    """Küçük ama iki rejimli reçete; testler alanlarını değiştirir."""
    doc = {
        "name": "t", "seed": 4200000, "duration_s": 4500, "preroll_orbits": 2, "epoch": [2027, 1, 1, 0, 0, 0],
        "orbit": {"altitude_m": 500000.0, "inclination_deg": 97.4},
        "schedules": {"standard": {"imaging_per_orbit": 1, "imaging_s": 300, "passes_per_orbit": 1, "pass_s": 600},
                      "dense": {"imaging_per_orbit": 2, "imaging_s": 300, "passes_per_orbit": 2, "pass_s": 600}},
        "regimes": {"standard": {"beta_abs_deg": [0, 30], "schedule": "standard"},
                    "shifted": {"beta_abs_deg": [50, 70], "schedule": "dense"}},
        "blocks": [{"regime": "standard", "nominal": 2, "faulty_per_family": 1},
                   {"regime": "shifted", "nominal": 1, "faulty_per_family": 0}],
        "families": ["bias", "stuck", "rw_friction"],
    }
    return doc | changes


@pytest.fixture(scope="module")
def small():
    recipe = load_recipe(RECIPES / "small.yaml")
    return recipe, make_plan(recipe)


# ---------------------------------------------------------------- plan: DS-01


def test_plan_is_deterministic_and_pinned(small):
    recipe, plan = small
    assert plan_digest(plan) == plan_digest(make_plan(load_recipe(RECIPES / "small.yaml")))
    # Tuzak teli: örnekleme kuralı, faults.yaml ya da numpy'nin akışı değişirse bu özet değişir. Bilerek
    # değiştirdiysen PLANNER_VERSION'ı artır ve özeti güncelle (eski veri kümeleri eski planla üretilmiştir).
    assert (recipe.hash, plan_digest(plan)[:16]) == ("533bac6c544fe298", "ac7af5f9ad5d5b27")
    other = make_plan(parse_recipe(recipe_doc(seed=4200001)))
    base = make_plan(parse_recipe(recipe_doc()))
    assert plan_digest(other) != plan_digest(base)
    assert [e["faults"] for e in other] != [e["faults"] for e in base]


def test_plan_has_the_runs_of_the_recipe(small):
    recipe, plan = small
    assert len(plan) == recipe.n_runs == 300
    assert [e["run_id"] for e in plan] == [f"run_{i:05d}" for i in range(300)]
    assert [e["seed"] for e in plan] == [recipe.seed + i for i in range(300)]  # tekil simülatör tohumları
    counts = Counter((e["regime"], e["kind"], e["faults"][0]["family"] if e["faults"] else "") for e in plan)
    assert counts[("standard", "nominal", "")] == 30 and counts[("shifted", "nominal", "")] == 6
    for family in FAULT_FAMILIES:
        assert counts[("standard", "faulty", family)] == 20 and counts[("shifted", "faulty", family)] == 2
    assert all(len(e["faults"]) == (e["kind"] == "faulty") for e in plan)  # v1: koşu başına en çok bir arıza
    assert {e["schedule"] for e in plan if e["regime"] == "shifted"} == {"dense"}
    assert all(e["campaign"] == {"name": "small", "hash": recipe.hash, "planner_version": planner.PLANNER_VERSION}
               for e in plan)


def test_full_and_small_recipes_differ_only_in_size():
    full, small_ = load_recipe(RECIPES / "full.yaml"), load_recipe(RECIPES / "small.yaml")
    assert full.n_runs == 3000 and small_.n_runs == 300  # DS-04
    assert (full.schedules, full.regimes, full.duration_s, full.preroll_orbits, full.epoch) == (
        small_.schedules, small_.regimes, small_.duration_s, small_.preroll_orbits, small_.epoch)
    assert not set(range(full.seed, full.seed + 3000)) & set(range(small_.seed, small_.seed + 300))
    # Rejim aralıkları splits.yaml E5 ile aynı (eğitim / test β aralıkları).
    import yaml
    e5 = yaml.safe_load((REPO / "configs/splits.yaml").read_text())["protocols"]["E5_operational_shift"]
    assert full.regimes["standard"]["beta_abs_deg"] == e5["train"]["beta_deg"]
    assert full.regimes["shifted"]["beta_abs_deg"] == e5["test"]["beta_deg"]
    assert (full.regimes["standard"]["schedule"], full.regimes["shifted"]["schedule"]) == (
        e5["train"]["schedule"], e5["test"]["schedule"])
    assert full.duration_s == FAULTS["timing"]["run_duration_s"]


def test_recipe_hash_covers_recipe_faults_yaml_and_planner_version(monkeypatch):
    base = parse_recipe(recipe_doc())
    assert parse_recipe(recipe_doc()).hash == base.hash
    assert parse_recipe(recipe_doc(preroll_orbits=3)).hash != base.hash
    changed = copy.deepcopy(FAULTS)
    changed["families"][0]["severity"] = [1.0, 9.0]
    assert parse_recipe(recipe_doc(), changed).hash != base.hash
    monkeypatch.setattr(planner, "PLANNER_VERSION", planner.PLANNER_VERSION + 1)
    assert parse_recipe(recipe_doc()).hash != base.hash


@pytest.mark.parametrize("change, message", [
    ({"sed": 1}, "bilinmeyen anahtar"),
    ({"seed": 1.5}, "seed"),
    ({"duration_s": 4200}, "arıza başlangıcına yer bırakmıyor"),
    ({"preroll_orbits": 0}, "preroll_orbits"),
    ({"families": ["bias", "gremlins"]}, "bilinmeyen aile"),
    ({"regimes": {"standard": {"beta_abs_deg": [0, 30], "schedule": "nope"}}}, "bilinmeyen takvim"),
    ({"regimes": {"standard": {"beta_abs_deg": [60, 80], "schedule": "standard"}}}, "ulaşılamaz"),
    ({"regimes": {"standard": {"beta_abs_deg": [30, 10], "schedule": "standard"}}}, "beta_abs_deg"),
    ({"blocks": [{"regime": "nope", "nominal": 1, "faulty_per_family": 0}]}, "bilinmeyen rejim"),
    ({"blocks": [{"regime": "standard", "nominal": -1, "faulty_per_family": 0}]}, "nominal"),
    ({"blocks": [{"regime": "standard", "nominal": 1}]}, "eksik anahtar"),
    ({"schedules": {"standard": {"imaging_per_orbit": 5, "imaging_s": 300, "passes_per_orbit": 1, "pass_s": 600}}},
     "öğle bölgesine sığmıyor"),
    ({"schedules": {"standard": {"imaging_per_orbit": 1, "imaging_s": 300, "passes_per_orbit": 4, "pass_s": 600}}},
     "kalanına sığmıyor"),
    ({"preroll_orbits": 40}, "simülatör sınırı"),
])
def test_recipe_errors_are_reported(change, message):
    doc = recipe_doc(**change)
    if "regimes" in change:
        doc["blocks"] = [{"regime": "standard", "nominal": 1, "faulty_per_family": 0}]
    with pytest.raises(ValueError, match=message):
        parse_recipe(doc)


# ---------------------------------------------------------------- plan: arızalar


def faults_of(plan, family, regime="standard"):
    return [e["faults"][0] for e in plan if e["faults"] and e["faults"][0]["family"] == family
            and e["regime"] == regime]


def test_fault_severity_follows_faults_yaml(small):
    _, plan = small
    for name, fam in FAMILY.items():
        s = np.array([f["severity"] for f in faults_of(plan, name)])
        if "severity" not in fam:  # süreli aileler şiddet taşımaz
            assert (s == 0).all()
            continue
        lo, hi = fam["severity"]
        assert ((np.abs(s) >= lo) & (np.abs(s) <= hi)).all(), name
        # Tabakalı: 20 koşu aralığın 20 dilimine birer birer düşer (E3 uçları boş kalmaz).
        q = np.log(np.abs(s) / lo) / math.log(hi / lo) if fam.get("sampling") == "log" else (np.abs(s) - lo) / (hi - lo)
        assert sorted(np.floor(q * 20).astype(int).tolist()) == list(range(20)), name
        if fam.get("signed"):
            assert (s > 0).sum() == (s < 0).sum() == 10, name
        else:
            assert (s > 0).all(), name
    assert [n for n, f in FAMILY.items() if f.get("signed")] == ["bias", "drift", "scale"]
    # Çarpan birimli aile log-düzgün: ortanca aritmetik değil geometrik ortaya yakın (×5 … ×50 → ~×16).
    assert 13.0 < np.median([f["severity"] for f in faults_of(plan, "rw_friction")]) < 19.0


def test_fault_targets_are_balanced_over_groups_and_components(small):
    _, plan = small
    groups = FAULTS["sensor_target_groups"]
    group_of = {c: g for g, cs in groups.items() for c in cs}
    for name in FAULT_FAMILIES:
        targets = [f["target"] for f in faults_of(plan, name)]
        if FAULT_LAYERS[name] == "sensor":
            assert all(CHANNELS[CHANNEL_INDEX[t]]["kind"] == "sensor" for t in targets)
            per_group = Counter(group_of[t] for t in targets)  # E4 her aile × grup çiftini ister
            assert set(per_group) == set(groups) and max(per_group.values()) - min(per_group.values()) <= 1, name
            assert max(Counter(targets).values()) <= 2, name  # 20 koşu / grup başına ≥ 8 kanal
        else:
            allowed = FAMILY[name].get("campaign_targets", FAULT_TARGETS[name])
            per_target = Counter(targets)
            assert set(per_target) == set(allowed) and max(per_target.values()) - min(per_target.values()) <= 1, name
    # solar_degradation: güneş yöneliminde neredeyse hiç üretmeyen +X ve +Y örneklenmez (T21b).
    assert {f["target"] for f in faults_of(plan, "solar_degradation")} == {"panel_my", "panel_dep"}


def test_fault_timing_profile_and_parameters(small):
    recipe, plan = small
    lo, hi = FAULTS["timing"]["onset_s"][0], recipe.duration_s + FAULTS["timing"]["onset_s"][1]
    for e in plan:
        for f in e["faults"]:
            fam = FAMILY[f["family"]]
            assert f["fault_id"] == 0
            assert lo <= f["t_onset"] <= hi and f["t_onset"] == int(f["t_onset"])  # ısınmadan sonra, ≥ 3000 s gözlem
            if "duration_s" in fam:
                length = (recipe.duration_s if f["t_end"] < 0 else f["t_end"]) - f["t_onset"]
                assert f["t_end"] == -1.0 or f["t_end"] < recipe.duration_s
                assert length <= fam["duration_s"][1] and (f["t_end"] < 0 or length >= fam["duration_s"][0])
            else:
                assert f["t_end"] == -1.0  # kalıcı
            if FAULT_LAYERS[f["family"]] == "sensor":
                assert "profile" not in f
            else:
                allowed = fam["profile"] if isinstance(fam["profile"], list) else [fam["profile"]]
                assert f["profile"] in allowed
                if f["profile"] == "ramp":
                    assert FAULTS["timing"]["ramp_s"][0] <= f["p"][0] <= FAULTS["timing"]["ramp_s"][1]
                else:
                    assert "p" not in f
            if f["family"] == "intermittent":
                assert fam["p"][0] <= f["p"][0] <= fam["p"][1]
    # stuck her zaman geçici (süre 300 … 3000 s, koşunun içinde); heater_stuck_on koşudan taşabilir.
    assert all(f["t_end"] > 0 for f in faults_of(plan, "stuck"))
    assert {f["profile"] for f in faults_of(plan, "rw_friction")} == {"step", "ramp"}
    assert {f["profile"] for f in faults_of(plan, "coating_degradation")} == {"ramp"}
    onsets = [f["t_onset"] for e in plan for f in e["faults"]]
    assert min(onsets) < lo + 600 and max(onsets) > hi - 600  # aralığın tamamı kullanılıyor


# ---------------------------------------------------------------- plan: yörünge ve takvim


def test_geometry_matches_the_nominal_run_constants():
    # Varsayılan koşu (LTAN 10:30, epoch 2027-01-01): tutulmalar [1360, 3470) ve [7030, 9140) s (Payload.cpp).
    assert geo.julian_date(2027, 1, 1) == 2461406.5
    beta = geo.beta_deg(10.5, 97.4, JD)
    assert beta == pytest.approx(-17.39, abs=0.01)
    period = geo.period_s(500e3)
    assert period == pytest.approx(5677.0, abs=0.5)
    assert geo.eclipse_fraction(500e3, beta) * period == pytest.approx(2110.0, abs=3.0)
    mid = (geo.noon_arg_lat_deg(10.5, 97.4, JD) / 360.0 + 0.5) % 1.0 * period
    assert mid == pytest.approx(0.5 * (1360 + 3470), abs=5.0)
    assert geo.eclipse_fraction(500e3, 69.0) == 0.0  # β* ≈ 68°'nin üstü tutulmasız
    assert geo.eclipse_fraction(500e3, 67.0) > 0.0


def test_ltan_for_beta_inverts_beta_and_knows_its_range():
    lo, hi = geo.beta_range_deg(97.4, JD)
    assert lo == pytest.approx(-59.6, abs=0.1) and hi == pytest.approx(74.4, abs=0.1)  # dik açıklık: asimetrik
    for target in (-55.0, -20.0, 0.0, 25.0, 70.0):
        ltan = geo.ltan_for_beta(target, 97.4, JD)
        assert 6.0 <= ltan <= 18.0 and geo.beta_deg(ltan, 97.4, JD) == pytest.approx(target, abs=1e-9)
    with pytest.raises(ValueError, match="ulaşılamaz"):
        geo.ltan_for_beta(-65.0, 97.4, JD)


def test_orbits_cover_the_regime_ranges_with_random_phase(small):
    recipe, plan = small
    for e in plan:
        lo, hi = recipe.regimes[e["regime"]]["beta_abs_deg"]
        assert lo <= e["beta_deg"] <= hi and e["beta_deg"] == abs(e["beta_signed_deg"])
        assert geo.beta_deg(e["ltan_hours"], 97.4, e["epoch_jd"]) == e["beta_signed_deg"]  # index'teki β, LTAN'ınki
        assert e["epoch_jd"] == JD  # epoch sabit: β yalnız LTAN ile taranır (#52)
        assert 0.0 <= e["orbit"]["arg_lat0_deg"] < 360.0
    std = [e for e in plan if e["regime"] == "standard"]
    assert 100 < sum(e["beta_signed_deg"] > 0 for e in std) < 170  # iki işaret de
    quadrants = Counter(int(e["orbit"]["arg_lat0_deg"] // 90) for e in std)
    assert len(quadrants) == 4 and min(quadrants.values()) > 45  # 270 koşu, çeyrek başına ~67: faz rastgele
    # |β| > 59,6° yalnız pozitif işarette ulaşılır; negatif çekiliş çevrilir, reddedilmez.
    high = [e["beta_signed_deg"] for e in make_plan(load_recipe(RECIPES / "full.yaml"))[2700:] if e["beta_deg"] > 60]
    assert len(high) > 50 and all(b > 0 for b in high)


def _noon_times(e, period):
    noon = geo.noon_arg_lat_deg(e["ltan_hours"], 97.4, e["epoch_jd"])
    t0 = ((noon - e["orbit"]["arg_lat0_deg"]) % 360.0) / 360.0 * period
    return t0 + period * np.arange(-20, 4)


def test_schedule_windows_respect_geometry_and_limits(small):
    recipe, plan = small
    period = geo.period_s(recipe.altitude_m)
    zone = planner.IMAGING_ZONE_S + planner.ORBIT_JITTER_S
    for e in plan:
        rule = recipe.schedules[e["schedule"]]
        noons = _noon_times(e, period)
        for where, horizon in ((e["payload"], e["duration_s"]), (e["preroll"], e["preroll"]["duration_s"])):
            for kind, length in (("imaging", rule["imaging_s"]), ("passes", rule["pass_s"])):
                w = np.array(where[kind]).reshape(-1, 2)
                assert len(w) <= planner.MAX_WINDOWS
                assert (w == np.floor(w)).all() and (w[:, 0] >= 0).all() and (w[:, 1] <= horizon).all()
                assert (w[:, 1] - w[:, 0] >= 1).all() and (w[:, 1] - w[:, 0] <= length).all()
                assert (w[1:, 0] > w[:-1, 1]).all(), (e["run_id"], kind)  # sıralı, çakışmasız
        # Koşu: görüntüleme pencereleri (dönüş payıyla) yörünge öğlesinin çevresinde, yani güneşte; geçişler
        # görüntüleme bölgesinin dışında.
        for start, end in e["payload"]["imaging"]:
            centre = 0.5 * (start + end)
            assert np.abs(noons - centre).min() <= zone + 0.5 * rule["imaging_s"]
            assert np.abs(noons - start).min() <= zone + 1 and np.abs(noons - end).min() <= zone + 1
        for start, end in e["payload"]["passes"]:
            assert np.abs(noons - start).min() >= zone + 200 and np.abs(noons - end).min() >= zone + 200
        full_orbits = e["duration_s"] // period
        assert len(e["payload"]["imaging"]) >= full_orbits * rule["imaging_per_orbit"]
        assert len(e["payload"]["passes"]) >= full_orbits * rule["passes_per_orbit"] - 1
        # Ön koşu: yörünge öğlesinde başlar (kestirici güneşi görerek açılır), ilk 600 s penceresiz, koşunun
        # t = 0'ında biter; en az `preroll_orbits` yörünge.
        pre = e["preroll"]
        assert np.abs(noons + pre["duration_s"]).min() <= 0.5
        assert recipe.preroll_orbits * period <= pre["duration_s"] + 1 <= (recipe.preroll_orbits + 1) * period + 1
        assert min(w[0] for w in pre["imaging"] + pre["passes"]) >= planner.PREROLL_QUIET_S
        assert pre["period_s"] == period and pre["orbits"] == recipe.preroll_orbits


def test_a_window_that_crosses_the_start_is_split_between_preroll_and_run(small):
    _, plan = small
    split = 0
    for e in plan:
        for kind in ("imaging", "passes"):
            if e["payload"][kind] and e["payload"][kind][0][0] == 0.0:
                split += 1
                assert e["preroll"][kind][-1][1] == e["preroll"]["duration_s"]  # ön koşu pencerenin içinde biter
    assert split > 10  # 300 koşuda sık rastlanan durum; süreklilik bozulmamalı


def test_dense_schedule_has_twice_the_activity(small):
    _, plan = small
    def seconds(e, kind):
        return sum(b - a for a, b in e["payload"][kind])
    std = [e for e in plan if e["schedule"] == "standard"]
    dense = [e for e in plan if e["schedule"] == "dense"]
    for kind in ("imaging", "passes"):
        ratio = np.mean([seconds(e, kind) for e in dense]) / np.mean([seconds(e, kind) for e in std])
        assert 1.7 < ratio < 2.3, kind


# ---------------------------------------------------------------- koşucu: DS-02


def campaign(tmp_path, name="raw", jobs=2, **kw):
    recipe = parse_recipe(recipe_doc(**kw.pop("doc", {})))
    lines: list[str] = []
    summary = run_campaign(recipe, tmp_path / name, jobs=jobs, report=lines.append, **kw)
    return recipe, summary, lines


@pytest.fixture(scope="module")
def produced(tmp_path_factory):
    if not runner.HOST_BINARY.exists():
        pytest.skip("build/cpp/satood_run yok (make test-cpp)")
    root = tmp_path_factory.mktemp("campaign")
    recipe, summary, lines = campaign(root)
    return root / "raw", recipe, summary, lines


def test_runner_produces_the_raw_run_contract(produced):
    raw, recipe, summary, _ = produced
    plan = make_plan(recipe)
    assert (summary.planned, summary.done, summary.skipped, summary.failed) == (6, 6, 0, {})
    assert sorted(p.name for p in raw.iterdir()) == [runner.LOG_NAME, *(e["run_id"] for e in plan)]
    for e in plan:
        d = raw / e["run_id"]
        assert sorted(p.name for p in d.iterdir()) == ["events.json", "params.json", "run.log", "telemetry.csv"]
        params = json.loads((d / "params.json").read_text())
        assert runner.plan_part(params, e) == e  # planın her anahtarı değişmeden
        assert params["source"] == "satood_run" and len(params["sim_commit"]) >= 40
        assert set(params["initial"]) == {"temp_k", "soc", "wheel_speed", "q", "w", "q_est", "gyro_bias_est"}
        assert params["preroll_check"]["safe_entries"] == 0
        assert abs(params["preroll_check"]["arg_lat_error_deg"]) < 1e-6
        assert len(json.loads((d / "events.json").read_text())) == len(e["faults"])
        # T23 dönüştürücüsünün bütün denetimleri (şema, zaman ekseni, etiket ↔ olay ↔ params).
        assert convert.check_run(convert.read_raw_run(d)) == [], e["run_id"]
    log = [json.loads(line) for line in (raw / runner.LOG_NAME).read_text().splitlines()]
    assert sorted(r["run_id"] for r in log) == [e["run_id"] for e in plan]
    assert all(r["status"] == "done" and r["backend"] == "host" and r["wall_s"] > 0 for r in log)


def test_runs_start_from_the_preroll_state_and_follow_their_schedule(produced):
    raw, recipe, _, _ = produced
    nodes = ["th.t_px", "th.t_mx", "th.t_py", "th.t_my", "th.t_pz", "th.t_mz", "th.t_batt", "th.t_obc",
             "th.t_payload", "th.t_rw"]
    for e in make_plan(recipe):
        tel = convert.read_raw_csv(raw / e["run_id"] / "telemetry.csv")
        params = json.loads((raw / e["run_id"] / "params.json").read_text())
        first = tel.loc[0, nodes].to_numpy() - (np.array(params["initial"]["temp_k"]) - 273.15)
        assert np.abs(first).max() < 1.5  # sensör gürültüsü (σ ≤ 0,2 K) payıyla başlangıç sıcaklıkları
        assert tel.loc[0, "eps.batt_soc_est"] == pytest.approx(params["initial"]["soc"], abs=1e-12)
        assert tel.loc[:30, "adcs.att_err"].max() < 3.0  # kestirici yönelimle başlıyor (π = çözüm yok)
        # Takvim: verici tam olarak geçiş pencerelerinde; görüntüleme yalnız kendi penceresinde ve güneşte.
        t = tel["t"].to_numpy()
        in_pass = np.zeros(len(t), bool)
        for a, b in e["payload"]["passes"]:
            in_pass |= (t >= a) & (t < b)
        if not (tel["fsw.mode"] == 2).any():
            assert (tel["com.tx_on"].to_numpy() == in_pass).all(), e["run_id"]
        in_img = np.zeros(len(t), bool)
        for a, b in e["payload"]["imaging"]:
            in_img |= (t >= a) & (t < b)
        imaging = tel["pl.state"].to_numpy() == 2
        assert not (imaging & ~in_img).any() and (tel.loc[imaging, "adcs.sun_valid"] == 1).all(), e["run_id"]
        if e["kind"] == "nominal":
            assert not (tel["fsw.mode"] == 2).any()  # arızasız koşuda SAFE yok
            assert imaging.sum() >= 0.9 * in_img[(t > 100)].sum() - 150  # pencerelerin tamamına yakını çekim


def test_planned_geometry_matches_the_simulated_orbit(produced):
    raw, recipe, _, _ = produced
    period = geo.period_s(recipe.altitude_m)
    checked = 0
    for e in make_plan(recipe):
        tel = convert.read_raw_csv(raw / e["run_id"] / "telemetry.csv")
        dark = 1.0 - tel["adcs.sun_valid"].to_numpy()
        expected = geo.eclipse_fraction(recipe.altitude_m, e["beta_signed_deg"])
        if expected == 0.0:
            assert dark.sum() == 0
            continue
        # 4 500 s tam yörünge değil: oran yerine tutulma giriş ve çıkış anlarını karşılaştır. Plan: tutulma ortası =
        # yörünge öğlesi + yarım periyot, yarı süresi analitik kesirden.
        middles = _noon_times(e, period) + 0.5 * period
        half = 0.5 * expected * period
        edges = np.flatnonzero(np.diff(dark)) + 1
        assert len(edges) >= 1, e["run_id"]  # güneşli yay da tutulma da koşudan kısa
        for i in edges:
            predicted = middles - half if dark[i] == 1 else middles + half
            assert np.abs(predicted - i).min() < 30.0, (e["run_id"], i)
        checked += len(edges)
    assert checked >= 8


def test_campaign_is_reproducible_and_independent_of_the_number_of_workers(produced, tmp_path):
    raw, recipe, _, _ = produced
    _, summary, _ = campaign(tmp_path, jobs=1)
    assert summary.done == 6
    for e in make_plan(recipe):
        for name in ("telemetry.csv", "events.json"):
            assert (tmp_path / "raw" / e["run_id"] / name).read_bytes() == (raw / e["run_id"] / name).read_bytes()
        a, b = (json.loads((r / e["run_id"] / "params.json").read_text()) for r in (tmp_path / "raw", raw))
        assert a == b  # başlangıç durumu dahil


def test_resume_skips_finished_runs_and_redoes_interrupted_ones(produced, tmp_path):
    raw, recipe, _, _ = produced
    shutil.copytree(raw, tmp_path / "raw")
    plan = make_plan(recipe)
    stamp = {e["run_id"]: (tmp_path / "raw" / e["run_id"] / "telemetry.csv").stat().st_mtime_ns for e in plan}
    _, again, _ = campaign(tmp_path)
    assert (again.done, again.skipped) == (0, 6)
    assert all((tmp_path / "raw" / r / "telemetry.csv").stat().st_mtime_ns == s for r, s in stamp.items())
    # Yarıda kesilmiş koşu: tamamlanma işareti (dizinin kendisi) yok, yarım dizin var.
    victim = plan[3]["run_id"]
    shutil.move(tmp_path / "raw" / victim, tmp_path / "raw" / f".tmp_{victim}")
    (tmp_path / "raw" / f".tmp_{victim}" / "telemetry.csv").write_text("yarım")
    assert status(recipe, tmp_path / "raw") == {"planned": 6, "done": 5, "failed": []}
    _, resumed, _ = campaign(tmp_path)
    assert (resumed.done, resumed.skipped, resumed.failed) == (1, 5, {})
    assert not (tmp_path / "raw" / f".tmp_{victim}").exists()
    assert (tmp_path / "raw" / victim / "telemetry.csv").read_bytes() == (raw / victim / "telemetry.csv").read_bytes()
    assert {r: (tmp_path / "raw" / r / "telemetry.csv").stat().st_mtime_ns for r in stamp if r != victim} == {
        r: s for r, s in stamp.items() if r != victim}


def test_a_run_directory_from_another_plan_is_not_silently_accepted(produced, tmp_path):
    raw, _, _, _ = produced
    shutil.copytree(raw, tmp_path / "raw")
    with pytest.raises(ValueError, match="başka bir planla üretilmiş"):
        campaign(tmp_path, doc={"seed": 4200001})


class _Flaky(HostBackend):
    """Seçilen koşularda simülatör çökmüş gibi davranır (kısmi çıktı bırakarak)."""

    def __init__(self, bad: set[str]):
        super().__init__()
        self.bad = bad

    def simulate(self, work: Path) -> None:
        if work.name.removeprefix(".tmp_") in self.bad:
            (work / self.csv_name).write_text("time\n0\n")
            raise runner.RunFailed("simülatör 139 koduyla çıktı")
        super().simulate(work)


@needs_sim
def test_a_failed_run_leaves_no_run_directory_and_does_not_stop_the_campaign(tmp_path):
    recipe, summary, _ = campaign(tmp_path, backend=_Flaky({"run_00001", "run_00004"}), jobs=3)
    assert summary.done == 4 and sorted(summary.failed) == ["run_00001", "run_00004"] and not summary.ok
    assert "139" in summary.failed["run_00001"]
    raw = tmp_path / "raw"
    for rid in ("run_00001", "run_00004"):
        assert not (raw / rid).exists()  # atomik: yarım koşu görünmez
        assert (raw / f".failed_{rid}" / "run.log").exists()  # inceleme için saklanır
    assert status(recipe, raw) == {"planned": 6, "done": 4, "failed": ["run_00001", "run_00004"]}
    assert convert.raw_run_dirs(raw) == sorted(raw / f"run_{i:05d}" for i in (0, 2, 3, 5))  # dönüştürücü görmez
    log = [json.loads(line) for line in (raw / runner.LOG_NAME).read_text().splitlines()]
    assert sum(r["status"] == "failed" for r in log) == 2
    # Sonraki çağrı yalnız hatalı koşuları yeniden dener.
    _, retry, _ = campaign(tmp_path)
    assert (retry.done, retry.skipped, retry.failed) == (2, 4, {})
    assert not list(raw.glob(".failed_*")) and status(recipe, raw)["done"] == 6


@needs_sim
def test_an_interrupt_stops_the_queue_and_the_next_call_resumes(tmp_path):
    class Interrupted(HostBackend):  # ikinci koşu sürerken Ctrl-C
        def simulate(self, work):
            if work.name.endswith("run_00001"):
                raise KeyboardInterrupt
            super().simulate(work)

    with pytest.raises(KeyboardInterrupt):
        campaign(tmp_path, backend=Interrupted(), jobs=1)
    raw = tmp_path / "raw"
    names = sorted(p.name for p in raw.iterdir() if p.is_dir())
    # Kuyruk durdu: kesilen koşu yarım, sıradakilerin çoğu hiç başlamadı (kesme ana iş parçacığına ulaşana kadar
    # işçi bir koşu daha almış olabilir).
    assert ".tmp_run_00001" in names and "run_00000" in names and "run_00005" not in names and len(names) <= 3
    recipe, resumed, _ = campaign(tmp_path)
    assert resumed.done >= 4 and resumed.done + resumed.skipped == 6
    assert status(recipe, raw) == {"planned": 6, "done": 6, "failed": []}


@needs_sim
def test_a_truncated_simulator_output_is_a_failure(tmp_path):
    class Short(HostBackend):
        def simulate(self, work):
            super().simulate(work)
            lines = (work / self.csv_name).read_text().splitlines(keepends=True)
            (work / self.csv_name).write_text("".join(lines[:-7]))

    _, summary, _ = campaign(tmp_path, backend=Short(), select=slice(0, 1))
    assert summary.done == 0 and "satır" in summary.failed["run_00000"]


@needs_sim
def test_an_unhealthy_preroll_or_a_missing_event_list_fails_the_run(tmp_path):
    class SafeInPreroll(HostBackend):  # arızasız işletim bu yörüngede SAFE'e girmiş gibi
        def preroll(self, work):
            super().preroll(work)
            state = json.loads((work / "initial.json").read_text())
            state["diagnostics"]["safe_entries"] = 1
            (work / "initial.json").write_text(json.dumps(state))

    class NoEvents(HostBackend):
        def simulate(self, work):
            super().simulate(work)
            (work / "events.json").unlink()

    _, summary, _ = campaign(tmp_path, name="a", backend=SafeInPreroll(), select=slice(0, 1))
    assert summary.done == 0 and "SAFE" in summary.failed["run_00000"]
    assert not (tmp_path / "a" / ".failed_run_00000" / "telemetry.csv").exists()  # koşu hiç başlamadı
    _, summary, _ = campaign(tmp_path, name="b", backend=NoEvents(), select=slice(0, 1))
    assert summary.done == 0 and "events.json" in summary.failed["run_00000"]


def test_preroll_health_check():
    ok = {"safe_entries": 0, "arg_lat_error_deg": 1e-9, "residual_k": 0.1}
    runner.check_preroll(ok)
    with pytest.raises(runner.RunFailed, match="SAFE"):
        runner.check_preroll(ok | {"safe_entries": 1})
    with pytest.raises(runner.RunFailed, match="fazında bitmedi"):
        runner.check_preroll(ok | {"arg_lat_error_deg": -0.05})


@needs_sim
def test_select_runs_a_slice_of_the_plan(tmp_path):
    recipe, summary, _ = campaign(tmp_path, select=slice(4, 6))
    assert (summary.planned, summary.done) == (2, 2)
    assert sorted(p.name for p in (tmp_path / "raw").glob("run_*")) == ["run_00004", "run_00005"]
    assert status(recipe, tmp_path / "raw")["done"] == 2


@needs_sim
def test_batches_are_converted_and_raw_runs_deleted(tmp_path):
    out = tmp_path / "ds"
    recipe, summary, _ = campaign(tmp_path, convert_to=out, version="0.t", batch=4, jobs=3)
    assert summary.done == 6 and summary.ok and summary.rejected == {}
    assert not list((tmp_path / "raw").glob("run_*"))  # ham koşular diskte birikmez
    index = pd.read_parquet(out / "index.parquet")
    plan = make_plan(recipe)
    assert list(index["run_id"]) == [e["run_id"] for e in plan]
    assert list(index["kind"]) == [e["kind"] for e in plan]
    assert np.allclose(index["beta_deg"], [e["beta_deg"] for e in plan])
    assert list(index["schedule"]) == [e["schedule"] for e in plan]
    assert list(index["source"]) == ["satood_run"] * 6
    assert convert.verify_manifest(out) == []
    manifest = json.loads((out / "manifest.json").read_text())
    assert manifest["campaign"] == [plan[0]["campaign"]]  # koşu başına değil, kampanya başına tek kayıt
    assert manifest["version"] == "0.t"
    # Devam: veri kümesine girmiş koşu yeniden koşulmaz.
    _, again, _ = campaign(tmp_path, convert_to=out, version="0.t")
    assert (again.done, again.skipped) == (0, 6)
    assert status(recipe, tmp_path / "raw", out)["done"] == 6
    with pytest.raises(ValueError, match="version"):
        campaign(tmp_path, convert_to=out)


@needs_sim
def test_a_rejected_run_is_reported_and_its_raw_directory_kept(tmp_path):
    class Mislabelled(HostBackend):  # simülatör arızayı uygulamış ama olay listesi boş: dönüştürücü reddeder
        def simulate(self, work):
            super().simulate(work)
            if work.name.endswith("run_00002"):
                (work / "events.json").write_text("[]")

    out = tmp_path / "ds"
    _, summary, _ = campaign(tmp_path, backend=Mislabelled(), convert_to=out, version="0.t")
    assert summary.done == 6 and not summary.ok and list(summary.rejected) == ["run_00002"]
    assert (tmp_path / "raw" / "run_00002").exists() and not (out / "runs" / "run_00002").exists()
    assert len(pd.read_parquet(out / "index.parquet")) == 5


@needs_sim
def test_preroll_brings_the_run_to_the_periodic_regime(tmp_path):
    # Tam uzunlukta bir arızasız koşu, 15 yörüngelik ön koşuyla ve onsuz (ADR-011'in ölçüsü). Onsuz: düğümler
    # 20 °C'den başlar, koşu boyunca tek yönde soğur (INTEGRATION.md: batarya 20 → 5 °C).
    recipe = parse_recipe(recipe_doc(duration_s=11400, preroll_orbits=15, families=[],
                                     blocks=[{"regime": "standard", "nominal": 1, "faulty_per_family": 0}]))
    summary = run_campaign(recipe, tmp_path / "raw", report=lambda line: None)
    assert summary.done == 1 and summary.max_residual_k < runner.RESIDUAL_WARN_K
    d = tmp_path / "raw" / "run_00000"
    warm = convert.read_raw_csv(d / "telemetry.csv")
    params = json.loads((d / "params.json").read_text())
    del params["initial"]
    (tmp_path / "cold.json").write_text(json.dumps(params))
    subprocess.run([str(runner.HOST_BINARY), "--params", str(tmp_path / "cold.json"), "--out",
                    str(tmp_path / "cold.csv")], check=True)
    cold = convert.read_raw_csv(tmp_path / "cold.csv")
    period = int(geo.period_s(recipe.altitude_m))

    def drift(tel, channel):  # son yörüngenin ortalaması − ilk yörüngenin ortalaması
        return tel[channel][-period:].mean() - tel[channel][:period].mean()

    for channel in ("th.t_obc", "th.t_payload", "th.t_rw"):
        assert abs(drift(warm, channel)) < 0.5, channel
        assert drift(cold, channel) < -5.0, channel
    assert abs(drift(warm, "eps.batt_soc_est")) < 0.01 < drift(cold, "eps.batt_soc_est")


# ---------------------------------------------------------------- komut satırı


def test_cli_plan_and_status(tmp_path, capsys):
    assert main(["plan", str(RECIPES / "smoke.yaml"), "--out", str(tmp_path / "plan.jsonl")]) == 0
    out = capsys.readouterr().out
    assert "14 koşu" in out and "coating_degradation" in out
    lines = (tmp_path / "plan.jsonl").read_text().splitlines()
    assert [json.loads(line)["run_id"] for line in lines] == [f"run_{i:05d}" for i in range(14)]
    assert main(["status", str(RECIPES / "smoke.yaml"), "--raw", str(tmp_path / "none")]) == 1
    assert "0/14" in capsys.readouterr().out


@needs_sim
def test_cli_run(tmp_path, capsys):
    recipe = tmp_path / "r.yaml"
    import yaml
    recipe.write_text(yaml.safe_dump(recipe_doc()))
    assert main(["run", str(recipe), "--raw", str(tmp_path / "raw"), "--jobs", "2", "--runs", "0:2"]) == 0
    assert "2 koşu: 2 üretildi" in capsys.readouterr().out
    assert main(["status", str(recipe), "--raw", str(tmp_path / "raw")]) == 1  # 2/6
