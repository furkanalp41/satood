"""T23: ham koşu → veri kümesi dönüştürücü (satood.io.convert). Her denetim kendi ihlalini yakalamalı ve geçersiz koşu
için çıktı oluşmamalı; hiçbir ham koşu dönüşümü durdurmamalı; gerçek simülatör çıktısı (satood_run derlenmişse) uçtan
uca dönüşüp T40 tarafından okunmalı."""

import gzip
import json
import shutil
import subprocess
from pathlib import Path

import numpy as np
import pandas as pd
import pytest

from satood import vv
from satood.data import Normalizer, WindowDataset
from satood.io import load_run
from satood.io.convert import (
    INDEX_COLUMNS,
    RawRun,
    build_index,
    check_run,
    convert_all,
    convert_run,
    expected_labels,
    main,
    read_raw_csv,
    read_raw_run,
    verify_manifest,
    write_manifest,
)
from satood.mock import generate_run
from satood.schema_gen import CHANNEL_NAMES, LABEL_COLUMNS

D = 1200  # test koşusu süresi (s); ham CSV sözleşmesi D + 1 satır (t = 0 … D)
BIAS = {"fault_id": 0, "family": "bias", "target": "adcs.gyro_x", "t_onset": 700.0, "t_end": float(D),
        "severity": 5.0}
REPO = Path(__file__).resolve().parents[2]


def base_params(run_id: str, seed: int, faults: list[dict], trick: bool = False) -> dict:
    p = {"run_id": run_id, "seed": seed, "duration_s": D, "faults": faults, "ltan_hours": 10.5, "beta_deg": 20.0,
         "schedule": "standard", "sim_commit": "abc123"}
    if trick:
        p |= {"trick_version": "25.1.1", "image_digest": "sha256:feed"}
    return p


def write_raw(raw_dir: Path, frame: pd.DataFrame, events: list[dict], params: dict, trick: bool = False) -> Path:
    raw_dir.mkdir(parents=True, exist_ok=True)
    if trick:  # Trick DR biçimi: "ad {birim}" başlığı, sağa yaslı sayılar
        header = ",".join(["sys.exec.out.time {s}", *(f"{c} {{--}}" for c in frame.columns[1:])])
        np.savetxt(raw_dir / "log_telemetry.csv", frame.to_numpy(), fmt="%20.17g", delimiter=",",
                   header=header, comments="")
    else:
        frame.rename(columns={"t": "time"}).to_csv(raw_dir / "telemetry.csv", index=False)
    (raw_dir / "events.json").write_text(json.dumps(events))
    (raw_dir / "params.json").write_text(json.dumps(params))
    return raw_dir


def mock_raw(root: Path, run_id: str, seed: int, fault: dict | None = None, trick: bool = False) -> Path:
    """Mock üretecinden simülatör biçiminde ham koşu: t = 0 … D (D + 1 satır), arıza en geç D'de biter."""
    spec = {k: v for k, v in (fault or {}).items() if k != "fault_id"} | {"profile": "step"}
    run = generate_run(run_id, seed, D + 1, spec if fault else None)
    frame = run.telemetry.join(run.labels.drop(columns="t"))
    return write_raw(root / run_id, frame, run.events, base_params(run_id, seed, [fault] if fault else [], trick),
                     trick)


@pytest.fixture
def raw(tmp_path):
    root = tmp_path / "raw"
    mock_raw(root, "run_00000", 1)
    mock_raw(root, "run_00001", 2, BIAS)
    return root


def problems_after(raw_dir: Path, edit) -> list[str]:
    """Ham koşuyu `edit` ile boz, sonra denetle."""
    run = read_raw_run(raw_dir)
    edit(run)
    return check_run(run)


def edit_json(path: Path, **changes) -> None:
    path.write_text(json.dumps({**json.loads(path.read_text()), **changes}))


# ---------------------------------------------------------------- okuma


def test_valid_runs_pass(raw):
    for d in sorted(raw.iterdir()):
        assert check_run(read_raw_run(d)) == []


def test_trick_header_with_units_is_parsed(tmp_path):
    d = mock_raw(tmp_path, "run_00007", 7, BIAS, trick=True)
    assert (d / "log_telemetry.csv").read_text().startswith("sys.exec.out.time {s},adcs.gyro_x {--},")
    run = read_raw_run(d)
    assert run.trick and list(run.frame.columns) == ["t", *CHANNEL_NAMES, *LABEL_COLUMNS]
    assert check_run(run) == []


def test_trick_run_needs_trick_version_and_image_digest(tmp_path):
    d = mock_raw(tmp_path, "run_00007", 7, BIAS, trick=True)
    params = json.loads((d / "params.json").read_text())
    del params["image_digest"]
    (d / "params.json").write_text(json.dumps(params))
    assert any("image_digest" in p for p in check_run(read_raw_run(d)))


def test_gzipped_csv_is_accepted(raw):
    d = raw / "run_00001"
    with open(d / "telemetry.csv", "rb") as src, gzip.open(d / "telemetry.csv.gz", "wb") as dst:
        shutil.copyfileobj(src, dst)
    (d / "telemetry.csv").unlink()
    assert check_run(read_raw_run(d)) == []


def test_unit_suffix_and_time_column_are_normalised(tmp_path):
    p = tmp_path / "x.csv"
    p.write_text("sys.exec.out.time {s},eps.bus_voltage {V}\n   0,  7.5\n   1,  7.6\n")
    df = read_raw_csv(p)
    assert list(df.columns) == ["t", "eps.bus_voltage"] and df["eps.bus_voltage"].tolist() == [7.5, 7.6]


def test_missing_events_file_means_nominal(raw):
    (raw / "run_00000" / "events.json").unlink()
    assert read_raw_run(raw / "run_00000").events == []


def test_the_simulators_last_row_is_dropped(raw, tmp_path):
    assert len(read_raw_run(raw / "run_00001").frame) == D + 1
    assert convert_run(raw / "run_00001", tmp_path / "out") == ("run_00001", [])
    assert len(load_run(tmp_path / "out" / "runs" / "run_00001").telemetry) == D


# ---------------------------------------------------------------- denetimler


def _swap(run):
    cols = list(run.frame.columns)
    cols[1], cols[2] = cols[2], cols[1]
    run.frame = run.frame[cols]


def _frame(fn):
    def edit(run):
        run.frame = fn(run.frame)
    return edit


def _set(col, t, value):
    def edit(run):
        run.frame.loc[run.frame["t"] == t, col] = value
    return edit


def _event(key, value):
    def edit(run):
        run.events[0][key] = value
    return edit


def _param(key, value):
    def edit(run):
        if value is None:
            run.params.pop(key)
        else:
            run.params[key] = value
    return edit


def _param_fault(key, value):
    def edit(run):
        run.params["faults"][0][key] = value
    return edit


def _both(key, value):
    """Olay ve params aynı (tutarlı) değeri taşısın: yalnız aralık/tür denetimi yakalayabilir."""
    def edit(run):
        run.events[0][key] = value
        run.params["faults"][0][key] = value
    return edit


def _shift_time(run):
    run.frame = run.frame.assign(t=run.frame["t"] + 0.5)


def _second_fault(run):
    extra = {**run.events[0], "fault_id": 1, "t_onset": 900.0}
    run.events.append(extra)
    run.params["faults"].append({**run.params["faults"][0], "fault_id": 1, "t_onset": 900.0})


def _late_fault(run):
    run.params["faults"].append({**run.params["faults"][0], "fault_id": 1, "t_onset": 650.0, "t_end": 5000.0})


VIOLATIONS = {
    # sözleşme / params
    "run_id mismatch": (_param("run_id", "run_99999"), "run_id"),
    "duration not integral": (_param("duration_s", 1200.5), "duration_s"),
    "seed missing": (_param("seed", None), "seed"),
    "seed not integer": (_param("seed", 2.5), "seed"),
    "ltan_hours null": (lambda run: run.params.update(ltan_hours=None), "ltan_hours"),
    "ltan_hours NaN": (lambda run: run.params.update(ltan_hours=float("nan")), "ltan_hours"),
    "beta_deg missing": (_param("beta_deg", None), "beta_deg"),
    "schedule missing": (_param("schedule", None), "schedule"),
    "sim_commit missing": (_param("sim_commit", None), "sim_commit"),
    "params fault without fault_id": (lambda run: run.params["faults"][0].pop("fault_id"), "fault_id"),
    "params fault scalar p": (_param_fault("p", 0.05), "p bir sayı listesi"),
    "params fault bad profile": (_param_fault("profile", "sine"), "profile"),
    # şema ve zaman ekseni
    "missing column": (_frame(lambda f: f.drop(columns="adcs.gyro_y")), "sütunlar"),
    "swapped columns": (_swap, "sıra farklı"),
    "time gap": (_frame(lambda f: f.drop(index=500).reset_index(drop=True)), "zaman"),
    "last row missing": (_frame(lambda f: f.iloc[:-1]), "zaman"),
    "too short": (_frame(lambda f: f.iloc[:-10]), "zaman"),
    "time values shifted": (_shift_time, "zaman"),
    # değerler
    "NaN": (_set("eps.bus_voltage", 900, np.nan), "sonlu olmayan"),
    "float32 overflow": (_set("eps.bus_voltage", 900, 1e40), "float32"),
    "negative float32 overflow": (_set("eps.bus_voltage", 900, -1e40), "float32"),
    # olaylar
    "missing event key": (lambda run: run.events[0].pop("severity"), "eksik anahtar"),
    "t_end before t_onset": (_event("t_end", 600.0), "t_onset < t_end"),
    "t_end after run": (_event("t_end", D + 5.0), "t_end ≤ duration_s"),
    "unknown family": (_event("family", "gremlins"), "bilinmeyen aile"),
    "list-valued family": (_event("family", ["bias"]), "bilinmeyen aile"),
    "target of wrong kind": (_event("target", "rw1"), "uygun olmayan hedef"),
    "list-valued target": (_event("target", ["adcs.gyro_x"]), "uygun olmayan hedef"),
    "family_code mismatch": (_event("family_code", 2), "family_code"),
    "target_id mismatch": (_event("target_id", 1), "target_id"),
    "non-integer fault_id": (_both("fault_id", "a"), "fault_id"),
    # ileti aralığı anmalı: yalnız "fault_id" etiket uyuşmazlığı iletisiyle de eşleşir ve aralık denetimi kaldırılsa
    # test yine geçerdi (#89 yeniden incelemesi)
    "fault_id overflows int16": (_both("fault_id", 40000), "0…32767"),
    "severity overflows float32": (_both("severity", 1e40), "float32"),
    "duplicate fault_id": (lambda run: run.events.append(dict(run.events[0])), "yineleniyor"),
    "two faults in one run": (_second_fault, "en çok 1 arıza"),
    # params ↔ events
    "params severity differs": (_param_fault("severity", 6.0), "severity params'ta"),
    "params onset differs": (_param_fault("t_onset", 650.0), "t_onset params'ta"),
    "params family differs": (_param_fault("family", "drift"), "family params'ta"),
    "params target differs": (_param_fault("target", "adcs.gyro_y"), "target params'ta"),
    "params profile differs": (_param_fault("profile", "ramp"), "profile params'ta"),
    "params ramp duration differs": (_param_fault("p", [120.0]), "p0 params'ta"),
    "fault rejected by sim": (lambda run: setattr(run, "events", []), "olay listesinde yok"),
    "unrequested fault": (lambda run: run.params.update(faults=[]), "params'ta yok"),
    "fault the sim should have clipped": (_late_fault, "olay listesinde yok"),
    # etiketler
    "label off at onset": (_set("fault_active", 700, 0), "fault_active"),
    "label before onset": (_set("fault_family", 699, 1), "fault_family"),
    "label wrong fault_id": (_set("fault_id", 800, 3), "fault_id"),
    "label wrong target": (_set("fault_target", 800, 2), "fault_target"),
    "label wrong severity": (_set("fault_severity", 800, 4.0), "fault_severity"),
}


@pytest.mark.parametrize("name", VIOLATIONS)
def test_each_check_catches_its_violation(raw, name):
    edit, expected = VIOLATIONS[name]
    problems = problems_after(raw / "run_00001", edit)
    assert problems and any(expected in p for p in problems), problems


def test_faults_starting_after_the_run_or_outlasting_it_are_clipped_like_the_simulator(raw):
    # params'ta koşudan sonra başlayan arıza olay listesinde yok; koşuyu aşan t_end koşu sonuna kırpılır: ikisi de geçer
    run = read_raw_run(raw / "run_00001")
    run.params["faults"][0]["t_end"] = 99999.0
    run.params["faults"].append({**run.params["faults"][0], "fault_id": 1, "t_onset": float(D)})
    assert check_run(run) == []


def test_invalid_run_writes_nothing_and_is_listed_in_rejected(raw, tmp_path):
    labels = pd.read_csv(raw / "run_00001" / "telemetry.csv")
    labels.loc[labels["time"] == 900, "fault_active"] = 0
    labels.to_csv(raw / "run_00001" / "telemetry.csv", index=False)
    out = tmp_path / "out"
    rejected = convert_all(raw, out)
    assert list(rejected) == ["run_00001"]
    assert json.loads((out / "rejected.json").read_text()) == rejected
    assert not (out / "runs" / "run_00001").exists() and not (out / "runs" / "run_00001.tmp").exists()
    assert (out / "runs" / "run_00000").exists()


def test_no_raw_run_can_abort_the_conversion(raw, tmp_path):
    (raw / "run_00001" / "params.json").write_text("{nope")
    (raw / "run_00002").mkdir()  # CSV'siz dizin
    mock_raw(raw, "run_00003", 3, BIAS)
    (raw / "run_00003" / "params.json").write_bytes(b'{"run_id": "\xff"}')  # UTF-8 değil
    mock_raw(raw, "run_00004", 4, BIAS)
    edit_json(raw / "run_00004" / "params.json", faults="not a list of faults")
    (raw / ".DS_Store").write_text("x")
    (raw / "run_00005.tmp").mkdir()  # koşu kimliği biçimine uymuyor
    rejected = convert_all(raw, tmp_path / "out")
    assert set(rejected) == {"run_00001", "run_00002", "run_00003", "run_00004", "run_00005.tmp"}
    assert [p.name for p in (tmp_path / "out" / "runs").iterdir()] == ["run_00000"]


def test_label_reconstruction_shows_the_earliest_active_fault():
    t = np.arange(10.0)
    events = [{"fault_id": 0, "family": "noise", "target": "adcs.mag_y", "t_onset": 4.0, "t_end": 8.0, "severity": 2.0},
              {"fault_id": 1, "family": "bias", "target": "adcs.gyro_x", "t_onset": 2.0, "t_end": 6.0, "severity": 1.0},
              {"fault_id": 2, "family": "rw_friction", "target": "rw1", "t_onset": 2.0, "t_end": 9.0, "severity": 3.0}]
    lab = expected_labels(events, t)
    # t=2..5: 1 ve 2 aynı anda başlıyor → listede önce gelen (1); t=6..8: yalnız 0 ve 2 → en erken başlayan (2)
    assert lab["fault_id"].tolist() == [-1, -1, 1, 1, 1, 1, 2, 2, 2, -1]
    assert lab["fault_target"].tolist()[6] == 105 and lab["fault_active"].sum() == 7


# ---------------------------------------------------------------- dönüştürme, index, manifest


def test_converted_dataset_is_readable_by_the_data_layer(raw, tmp_path):
    out = tmp_path / "out"
    assert convert_all(raw, out) == {}
    build_index(out)
    write_manifest(out, "1.0")
    idx = pd.read_parquet(out / "index.parquet")
    assert list(idx.columns) == INDEX_COLUMNS
    assert idx[["run_id", "kind", "family", "target", "profile", "beta_deg", "schedule"]].values.tolist() == [
        ["run_00000", "nominal", "", "", "", 20.0, "standard"],
        ["run_00001", "faulty", "bias", "adcs.gyro_x", "", 20.0, "standard"]]  # sensör ailesinde profil yok
    raw_frame = read_raw_run(raw / "run_00001").frame.iloc[:D]
    run = load_run(out / "runs" / "run_00001")
    assert np.array_equal(run.telemetry[CHANNEL_NAMES].to_numpy(),
                          raw_frame[CHANNEL_NAMES].to_numpy().astype(np.float32))
    norm = Normalizer.fit(out, ["run_00000"])
    assert norm.meta["dataset_version"] == "1.0"
    assert len(WindowDataset(out, ["run_00001"], norm, L=32)) > 0


def test_safe_entered_is_derived_from_the_telemetry(raw, tmp_path):
    csv = raw / "run_00000" / "telemetry.csv"
    df = pd.read_csv(csv)
    df["fsw.mode"] = 0.0
    df.to_csv(csv, index=False)
    mock_raw(raw, "run_00002", 3)
    safe_once = np.where(df["time"] == 999, 2.0, 0.0)  # aynı nominal tablo, yalnız tek saniyede SAFE
    df.assign(**{"fsw.mode": safe_once}).to_csv(raw / "run_00002" / "telemetry.csv", index=False)
    out = tmp_path / "out"
    convert_all(raw, out)
    build_index(out)
    idx = pd.read_parquet(out / "index.parquet").set_index("run_id")
    assert not idx.loc["run_00000", "safe_entered"] and idx.loc["run_00002", "safe_entered"]


def test_conversion_is_resumable_and_rejected_json_accumulates(raw, tmp_path):
    out = tmp_path / "out"
    edit_json(raw / "run_00001" / "params.json", schedule="")  # 1. parti: run_00001 reddedilir
    assert set(convert_all(raw, out)) == {"run_00001"}
    before = (out / "runs" / "run_00000" / "telemetry.parquet").stat().st_mtime_ns
    shutil.rmtree(raw / "run_00001")  # T22: dönüştürülen/reddedilen ham koşu silinir, yeni parti gelir
    mock_raw(raw, "run_00002", 3)
    assert convert_all(raw, out) == {}
    assert (out / "runs" / "run_00000" / "telemetry.parquet").stat().st_mtime_ns == before
    assert (out / "runs" / "run_00002").exists()
    assert set(json.loads((out / "rejected.json").read_text())) == {"run_00001"}  # 1. partinin reti korunur
    # Reddedilen koşu düzeltilip yeniden gelince kabul edilir ve ret listesinden düşer.
    mock_raw(raw, "run_00001", 2, BIAS)
    assert convert_all(raw, out) == {}
    assert json.loads((out / "rejected.json").read_text()) == {} and (out / "runs" / "run_00001").exists()


def test_a_regenerated_raw_run_does_not_silently_keep_the_old_output(raw, tmp_path):
    out = tmp_path / "out"
    convert_all(raw, out)
    shutil.rmtree(raw / "run_00000")
    mock_raw(raw, "run_00000", 42)  # aynı kimlik, başka tohum
    rejected = convert_all(raw, out)
    assert list(rejected) == ["run_00000"] and "farklı bir params.json" in rejected["run_00000"][0]


def test_a_leftover_tmp_directory_is_not_part_of_the_dataset(raw, tmp_path):
    out = tmp_path / "out"
    convert_all(raw, out)
    shutil.copytree(out / "runs" / "run_00000", out / "runs" / "run_00009.tmp")  # yarıda kalmış yazım
    (out / "runs" / ".DS_Store").write_text("x")
    build_index(out)
    write_manifest(out, "1.0")
    assert pd.read_parquet(out / "index.parquet")["run_id"].tolist() == ["run_00000", "run_00001"]
    manifest = json.loads((out / "manifest.json").read_text())
    assert not any(".tmp" in p or "DS_Store" in p for p in manifest["files"])
    assert verify_manifest(out) == []


def test_index_refuses_multi_fault_runs(raw, tmp_path):
    out = tmp_path / "out"
    convert_all(raw, out)
    events = json.loads((out / "runs" / "run_00001" / "events.json").read_text())
    (out / "runs" / "run_00001" / "events.json").write_text(json.dumps(events + [{**events[0], "fault_id": 1}]))
    with pytest.raises(ValueError, match="tek arıza"):
        build_index(out)


def _dataset(raw, out, jobs=1):
    convert_all(raw, out, jobs=jobs)
    build_index(out)
    write_manifest(out, "1.0")
    return json.loads((out / "manifest.json").read_text())


def test_manifest_is_deterministic(raw, tmp_path):
    a = _dataset(raw, tmp_path / "a")
    b = _dataset(raw, tmp_path / "b", jobs=2)
    assert a == b
    assert a["counts"] == {"runs": 2, "nominal": 1, "faulty": 1, "by_family": {"bias": 1}}
    assert a["sim"] == {"sim_commit": "abc123", "trick_version": None, "image_digest": None}
    assert a["channels"] == CHANNEL_NAMES and a["faults_version"] == 0
    assert "runs/run_00001/telemetry.parquet" in a["files"]


def test_verify_manifest_catches_a_single_byte_change(raw, tmp_path):
    out = tmp_path / "out"
    _dataset(raw, out)
    assert verify_manifest(out) == []
    p = out / "runs" / "run_00001" / "labels.parquet"
    data = bytearray(p.read_bytes())
    data[len(data) // 2] ^= 0x01
    p.write_bytes(bytes(data))
    assert verify_manifest(out) == ["değişmiş: runs/run_00001/labels.parquet"]


def test_verify_manifest_catches_missing_and_extra_files(raw, tmp_path):
    out = tmp_path / "out"
    _dataset(raw, out)
    (out / "runs" / "run_00000" / "events.json").unlink()
    (out / "runs" / "run_00000" / "notes.txt").write_text("x")
    assert verify_manifest(out) == ["eksik: runs/run_00000/events.json",
                                    "manifest'te olmayan dosya: runs/run_00000/notes.txt"]


def test_verify_manifest_catches_a_hand_edited_dataset_hash(raw, tmp_path):
    out = tmp_path / "out"
    _dataset(raw, out)
    edit_json(out / "manifest.json", dataset_sha256="0" * 64)
    assert verify_manifest(out) == ["dataset_sha256 dosya listesiyle uyuşmuyor (manifest elle değiştirilmiş)"]


def test_runs_from_different_sim_commits_cannot_share_a_dataset(raw, tmp_path):
    edit_json(raw / "run_00001" / "params.json", sim_commit="other")
    out = tmp_path / "out"
    convert_all(raw, out)
    build_index(out)
    with pytest.raises(ValueError, match="sim_commit"):
        write_manifest(out, "1.0")


def test_cli_sim_commit_cannot_contradict_the_runs(raw, tmp_path):
    out = tmp_path / "out"
    convert_all(raw, out)
    build_index(out)
    with pytest.raises(ValueError, match="çelişiyor"):
        write_manifest(out, "1.0", {"sim_commit": "zzz"})
    write_manifest(out, "1.0", {"sim_commit": "abc123", "image_digest": "sha256:feed"})  # params'ta yoksa CLI'dan
    assert json.loads((out / "manifest.json").read_text())["sim"]["image_digest"] == "sha256:feed"


def test_trick_version_on_only_some_runs_is_an_error(raw, tmp_path):
    edit_json(raw / "run_00001" / "params.json", trick_version="25.1.1")
    out = tmp_path / "out"
    convert_all(raw, out)
    build_index(out)
    with pytest.raises(ValueError, match="bir kısmında"):
        write_manifest(out, "1.0")


def test_cli_exit_code_reports_rejections(raw, tmp_path, capsys):
    assert main([str(raw), str(tmp_path / "ok"), "--version", "1.0"]) == 0
    (raw / "run_00001" / "events.json").write_text("[]")
    assert main([str(raw), str(tmp_path / "bad"), "--version", "1.0"]) == 1
    assert "run_00001" in capsys.readouterr().err


def test_cli_with_every_run_rejected_or_no_runs_at_all(raw, tmp_path, capsys):
    for d in raw.iterdir():
        edit_json(d / "params.json", sim_commit="")  # ör. T22 ile anahtar adı uyuşmazlığı: hepsi reddedilir
    assert main([str(raw), str(tmp_path / "out"), "--version", "1.0"]) == 1
    err = capsys.readouterr().err
    assert "run_00000: params.sim_commit zorunlu" in err and "hiç koşu yok" in err
    assert pd.read_parquet(tmp_path / "out" / "index.parquet").empty
    assert verify_manifest(tmp_path / "out") == []
    (tmp_path / "empty").mkdir()
    assert main([str(tmp_path / "empty"), str(tmp_path / "out2"), "--version", "1.0"]) == 1


# ---------------------------------------------------------------- gerçek simülatör çıktısı


@pytest.fixture
def sim_raw(tmp_path):
    if not vv.SATOOD_RUN.exists():
        pytest.skip("build/cpp/satood_run yok (make test-cpp)")
    root = tmp_path / "raw"
    runs = {"run_00000": [], "run_00001": [{"fault_id": 0, "family": "drift", "target": "eps.batt_current",
                                            "t_onset": 700, "t_end": -1, "severity": 2.0}],
            "run_00002": [{"fault_id": 0, "family": "rw_friction", "target": "rw1", "t_onset": 650, "t_end": 1000,
                           "severity": 4.0, "profile": "ramp", "p": [120.0]}]}
    for k, (rid, faults) in enumerate(runs.items()):
        d = root / rid
        d.mkdir(parents=True)
        cmd = [str(vv.SATOOD_RUN), "--seed", str(k + 1), "--duration", str(D), "--labels",
               "--out", str(d / "telemetry.csv"), "--events", str(d / "events.json")]
        for f in faults:
            spec = [f["family"], f["target"], f["t_onset"], f["t_end"], f["severity"]]
            if "profile" in f:
                spec += [f["profile"], *f["p"]]
            cmd += ["--fault", ",".join(map(str, spec))]
        subprocess.run(cmd, check=True, capture_output=True)
        (d / "params.json").write_text(json.dumps(base_params(rid, k + 1, faults)))
    return root


def test_simulator_runs_convert_end_to_end(sim_raw, tmp_path):
    out = tmp_path / "out"
    assert convert_all(sim_raw, out, jobs=2) == {}
    build_index(out)
    write_manifest(out, "1.0")
    assert verify_manifest(out) == []
    idx = pd.read_parquet(out / "index.parquet").set_index("run_id")
    assert idx.loc["run_00002", ["family", "target", "profile", "t_end"]].tolist() == ["rw_friction", "rw1", "ramp",
                                                                                        1000.0]
    assert idx.loc["run_00001", "t_end"] == D  # ucu açık arıza koşu sonuna kırpıldı
    assert not idx["safe_entered"].any()  # rate-limited slew sonrası nominal koşular SAFE'e girmiyor (#79)
    lab = load_run(out / "runs" / "run_00002").labels
    active = lab.loc[lab["fault_active"] == 1, "t"]
    assert (active.min(), active.max()) == (650, 999)
    assert set(lab.loc[lab["fault_active"] == 1, "fault_target"]) == {105}
    raw_frame = read_raw_run(sim_raw / "run_00001").frame.iloc[:D]
    assert np.array_equal(load_run(out / "runs" / "run_00001").telemetry[CHANNEL_NAMES].to_numpy(),
                          raw_frame[CHANNEL_NAMES].to_numpy().astype(np.float32))
    ds = WindowDataset(out, ["run_00001", "run_00002"], Normalizer.fit(out, ["run_00000"]), L=32)
    assert ds.labels().max() == 1


def test_trick_fault_run_passes_every_check():
    # `make run-fault` çıktısı (8 üst üste binen arıza, Trick DR biçimi). Etiketleri olay listesinden yeniden kurmak
    # FaultInjector::label ile aynı sonucu vermeli. Çıktı git'te yok; yerelde varsa denenir. v1 veri kümesine girmez
    # (koşu başına tek arıza), bu yüzden max_faults=None.
    run_dir = REPO / "sim" / "RUN_fault"
    if not (run_dir / "log_telemetry.csv").exists():
        pytest.skip("sim/RUN_fault çıktısı yok (make run-fault)")
    faults = json.loads((run_dir / "faults.json").read_text())
    params = base_params("run_00000", 0, [{"fault_id": k, **f} for k, f in enumerate(faults)], trick=True)
    run = RawRun(run_id="run_00000", frame=read_raw_csv(run_dir / "log_telemetry.csv"),
                 events=json.loads((run_dir / "events.json").read_text()), params=params | {"duration_s": 11400},
                 trick=True)
    assert len(run.events) == 8 and check_run(run, max_faults=None) == []
    assert any("en çok 1 arıza" in p for p in check_run(run))
