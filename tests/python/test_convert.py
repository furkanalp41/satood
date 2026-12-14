"""T23: ham koşu → veri kümesi dönüştürücü (satood.io.convert). Her denetim kendi ihlalini yakalamalı ve geçersiz koşu
için çıktı oluşmamalı; gerçek simülatör çıktısı (satood_run derlenmişse) uçtan uca dönüşüp T40 tarafından okunmalı."""

import json
from pathlib import Path

import numpy as np
import pandas as pd
import pytest

from satood import vv
from satood.data import Normalizer, WindowDataset
from satood.io import load_run
from satood.io.convert import (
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

D = 1200  # test koşusu süresi (s)
BIAS = {"family": "bias", "target": "adcs.gyro_x", "t_onset": 700.0, "t_end": float(D), "severity": 5.0,
        "profile": "step"}
REPO = Path(__file__).resolve().parents[2]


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
    run = generate_run(run_id, seed, D, dict(fault) if fault else None)
    frame = run.telemetry.join(run.labels.drop(columns="t"))
    params = {"run_id": run_id, "seed": seed, "duration_s": D, "faults": [fault] if fault else []}
    return write_raw(root / run_id, frame, run.events, params, trick)


@pytest.fixture
def raw(tmp_path):
    root = tmp_path / "raw"
    mock_raw(root, "run_00000", 1)
    mock_raw(root, "run_00001", 2, BIAS)
    return root


def problems_after(raw_dir: Path, edit) -> list[str]:
    """Ham dosyayı `edit` ile boz, sonra denetle."""
    run = read_raw_run(raw_dir)
    edit(run)
    return check_run(run)


# ---------------------------------------------------------------- okuma


def test_valid_runs_pass(raw):
    for d in sorted(raw.iterdir()):
        assert check_run(read_raw_run(d)) == []


def test_trick_header_with_units_is_parsed(tmp_path):
    d = mock_raw(tmp_path, "run_00007", 7, BIAS, trick=True)
    assert (d / "log_telemetry.csv").read_text().startswith("sys.exec.out.time {s},adcs.gyro_x {--},")
    run = read_raw_run(d)
    assert list(run.frame.columns) == ["t", *CHANNEL_NAMES, *LABEL_COLUMNS]
    assert check_run(run) == []


def test_unit_suffix_and_time_column_are_normalised(tmp_path):
    p = tmp_path / "x.csv"
    p.write_text("sys.exec.out.time {s},eps.bus_voltage {V}\n   0,  7.5\n   1,  7.6\n")
    df = read_raw_csv(p)
    assert list(df.columns) == ["t", "eps.bus_voltage"] and df["eps.bus_voltage"].tolist() == [7.5, 7.6]


def test_missing_events_file_means_nominal(raw):
    (raw / "run_00000" / "events.json").unlink()
    assert read_raw_run(raw / "run_00000").events == []


def test_the_simulators_extra_last_row_is_dropped(tmp_path):
    # satood_run ve Trick t = duration_s satırını da yazar; veri kümesi [0, duration_s) aralığıdır.
    run = generate_run("run_00003", 3, D + 1, dict(BIAS))
    frame = run.telemetry.join(run.labels.drop(columns="t"))
    d = write_raw(tmp_path / "run_00003", frame, run.events,
                  {"run_id": "run_00003", "seed": 3, "duration_s": D, "faults": [BIAS]})
    assert convert_run(d, tmp_path / "out") == ("run_00003", [])
    assert len(load_run(tmp_path / "out" / "runs" / "run_00003").telemetry) == D


# ---------------------------------------------------------------- denetimler


def _swap(run):
    cols = list(run.frame.columns)
    cols[1], cols[2] = cols[2], cols[1]
    run.frame = run.frame[cols]


def _set(col, t, value):
    def edit(run):
        run.frame.loc[run.frame["t"] == t, col] = value
    return edit


def _event(key, value):
    def edit(run):
        run.events[0][key] = value
    return edit


def _param_fault(key, value):
    def edit(run):
        run.params["faults"][0][key] = value
    return edit


VIOLATIONS = {
    "missing column": (lambda run: setattr(run, "frame", run.frame.drop(columns="adcs.gyro_y")), "sütunlar"),
    "swapped columns": (_swap, "sıra farklı"),
    "time gap": (lambda run: setattr(run, "frame", run.frame.drop(index=500).reset_index(drop=True)), "zaman"),
    "too short": (lambda run: setattr(run, "frame", run.frame.iloc[:-10]), "zaman"),
    "NaN": (_set("eps.bus_voltage", 900, np.nan), "sonlu olmayan"),
    "float32 overflow": (_set("eps.bus_voltage", 900, 1e40), "float32"),
    "label off at onset": (_set("fault_active", 700, 0), "fault_active"),
    "label before onset": (_set("fault_family", 699, 1), "fault_family"),
    "label wrong severity": (_set("fault_severity", 800, 4.0), "fault_severity"),
    "t_end before t_onset": (_event("t_end", 600.0), "t_onset < t_end"),
    "unknown family": (_event("family", "gremlins"), "bilinmeyen aile"),
    "target of wrong kind": (_event("target", "rw1"), "uygun olmayan hedef"),
    "family_code mismatch": (_event("family_code", 2), "family_code"),
    "params severity differs": (_param_fault("severity", 6.0), "severity params'ta"),
    "params onset differs": (_param_fault("t_onset", 650.0), "t_onset params'ta"),
    "fault rejected by sim": (lambda run: setattr(run, "events", []), "olay listesinde yok"),
    "unrequested fault": (lambda run: run.params.update(faults=[]), "params'ta yok"),
    "run_id mismatch": (lambda run: run.params.update(run_id="run_99999"), "run_id"),
    "duration not integral": (lambda run: run.params.update(duration_s=1200.5), "duration_s"),
}


@pytest.mark.parametrize("name", VIOLATIONS)
def test_each_check_catches_its_violation(raw, name):
    edit, expected = VIOLATIONS[name]
    problems = problems_after(raw / "run_00001", edit)
    assert problems and any(expected in p for p in problems), problems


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


def test_unreadable_raw_run_is_rejected_not_raised(raw, tmp_path):
    (raw / "run_00001" / "params.json").write_text("{nope")
    (raw / "run_00002").mkdir()  # CSV'siz dizin
    rejected = convert_all(raw, tmp_path / "out")
    assert set(rejected) == {"run_00001", "run_00002"}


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
    assert idx[["run_id", "kind", "family", "target"]].values.tolist() == [
        ["run_00000", "nominal", "", ""], ["run_00001", "faulty", "bias", "adcs.gyro_x"]]
    raw_frame = read_raw_run(raw / "run_00001").frame
    run = load_run(out / "runs" / "run_00001")
    assert np.array_equal(run.telemetry[CHANNEL_NAMES].to_numpy(),
                          raw_frame[CHANNEL_NAMES].to_numpy().astype(np.float32))
    norm = Normalizer.fit(out, ["run_00000"])
    assert norm.meta["dataset_version"] == "1.0"
    ds = WindowDataset(out, ["run_00001"], norm, L=32)
    assert len(ds) > 0


def test_conversion_is_resumable(raw, tmp_path):
    out = tmp_path / "out"
    convert_all(raw, out)
    before = (out / "runs" / "run_00000" / "telemetry.parquet").stat().st_mtime_ns
    mock_raw(raw, "run_00002", 3)
    assert convert_all(raw, out) == {}
    assert (out / "runs" / "run_00000" / "telemetry.parquet").stat().st_mtime_ns == before
    assert (out / "runs" / "run_00002").exists()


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
    write_manifest(out, "1.0", {"sim_commit": "abc123"})
    return json.loads((out / "manifest.json").read_text())


def test_manifest_is_deterministic(raw, tmp_path):
    a = _dataset(raw, tmp_path / "a")
    b = _dataset(raw, tmp_path / "b", jobs=2)
    assert a == b
    assert a["counts"] == {"runs": 2, "nominal": 1, "faulty": 1, "by_family": {"bias": 1}}
    assert a["sim"]["sim_commit"] == "abc123" and a["channels"] == CHANNEL_NAMES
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


def test_runs_from_different_sim_commits_cannot_share_a_dataset(raw, tmp_path):
    for k, rid in enumerate(["run_00000", "run_00001"]):
        p = raw / rid / "params.json"
        p.write_text(json.dumps({**json.loads(p.read_text()), "sim_commit": f"c{k}"}))
    out = tmp_path / "out"
    convert_all(raw, out)
    build_index(out)
    with pytest.raises(ValueError, match="sim_commit"):
        write_manifest(out, "1.0")


def test_cli_exit_code_reports_rejections(raw, tmp_path, capsys):
    assert main([str(raw), str(tmp_path / "ok"), "--version", "1.0"]) == 0
    (raw / "run_00001" / "events.json").write_text("[]")
    assert main([str(raw), str(tmp_path / "bad"), "--version", "1.0"]) == 1
    assert "run_00001" in capsys.readouterr().err


# ---------------------------------------------------------------- gerçek simülatör çıktısı


@pytest.fixture
def sim_raw(tmp_path):
    import subprocess

    if not vv.SATOOD_RUN.exists():
        pytest.skip("build/cpp/satood_run yok (make test-cpp)")
    root = tmp_path / "raw"
    runs = {"run_00000": [], "run_00001": [{"family": "drift", "target": "eps.batt_current", "t_onset": 700,
                                            "t_end": -1, "severity": 2.0}],
            "run_00002": [{"family": "rw_friction", "target": "rw1", "t_onset": 650, "t_end": 1000, "severity": 4.0,
                           "profile": "ramp", "p": [120.0]}]}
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
        (d / "params.json").write_text(json.dumps({"run_id": rid, "seed": k + 1, "duration_s": D, "faults": faults}))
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
    # FaultInjector::label ile aynı sonucu vermeli. Çıktı git'te yok; yerelde varsa denenir.
    run_dir = REPO / "sim" / "RUN_fault"
    if not (run_dir / "log_telemetry.csv").exists():
        pytest.skip("sim/RUN_fault çıktısı yok (make run-fault)")
    run = RawRun(run_id="run_fault", frame=read_raw_csv(run_dir / "log_telemetry.csv"),
                 events=json.loads((run_dir / "events.json").read_text()),
                 params={"run_id": "run_fault", "seed": 0, "duration_s": 11400,
                         "faults": json.loads((run_dir / "faults.json").read_text())})  # Trick koşusunun istekleri
    assert len(run.events) == 8 and check_run(run) == []
