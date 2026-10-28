"""T40: train-nominal normalizasyon ve sonu-hizalı pencereleme (ML-03, sızıntı kuralları 1, 2, 4)."""

from pathlib import Path

import numpy as np
import pandas as pd
import pytest

from satood.data import Normalizer, WindowDataset, check_disjoint, select_channels
from satood.io import load_run, write_run
from satood.mock import generate_dataset, generate_run
from satood.schema_gen import CHANNEL_INDEX, CHANNEL_NAMES, CHANNELS

DURATION = 4500  # mock arızayı [1200, süre − 3000) aralığına koyar
L = 32


@pytest.fixture(scope="module")
def mock_root(tmp_path_factory) -> Path:
    root = tmp_path_factory.mktemp("mock")
    generate_dataset(root, n_nominal=4, n_faulty=2, seed=7, duration_s=DURATION)
    return root


@pytest.fixture(scope="module")
def index(mock_root) -> pd.DataFrame:
    return pd.read_parquet(mock_root / "index.parquet")


@pytest.fixture(scope="module")
def nominal_ids(index) -> list[str]:
    return list(index.loc[index["kind"] == "nominal", "run_id"])


@pytest.fixture(scope="module")
def faulty_ids(index) -> list[str]:
    return list(index.loc[index["kind"] == "faulty", "run_id"])


@pytest.fixture(scope="module")
def norm(mock_root, nominal_ids) -> Normalizer:
    return Normalizer.fit(mock_root, nominal_ids[:3])


# --- normalizasyon (kural 2) ---------------------------------------------------------------------------------

def test_train_nominal_is_standardized_and_flags_scaled(mock_root, nominal_ids, norm):
    tel = [load_run(mock_root / "runs" / r).telemetry for r in nominal_ids[:3]]
    x = np.concatenate([norm.transform(t[t["t"] >= 600.0]) for t in tel])  # istatistik ısınma sonrasından
    for j, ch in enumerate(CHANNELS):
        if ch["kind"] == "flag":
            assert x[:, j].min() >= 0.0 and x[:, j].max() <= 1.0, ch["name"]
        elif norm.scale[j] > ch["sigma_ref"]:  # std tabanına takılmayan kanallar tam standart
            assert abs(x[:, j].mean()) < 1e-3, ch["name"]
            assert abs(x[:, j].std() - 1.0) < 1e-3, ch["name"]


def test_std_floor_is_sigma_ref(tmp_path, norm):
    for j, ch in enumerate(CHANNELS):
        if ch["kind"] != "flag":
            assert norm.scale[j] >= ch["sigma_ref"] and norm.scale[j] > 0, ch["name"]
    # Nominalde sabit bir kanal: std = 0 → taban sigma_ref; küçük bir sapma dev bir z-skoru üretmez.
    run = generate_run("run_00000", seed=2, duration_s=1300)
    run.telemetry["adcs.gyro_x"] = 0.001
    write_run(tmp_path, run)
    flat = Normalizer.fit(tmp_path, ["run_00000"])
    j = CHANNEL_INDEX["adcs.gyro_x"]
    assert flat.scale[j] == CHANNELS[j]["sigma_ref"]
    assert abs((0.001 + CHANNELS[j]["sigma_ref"] - flat.offset[j]) / flat.scale[j] - 1.0) < 1e-6


def test_faulty_run_rejected_by_fit(mock_root, nominal_ids, faulty_ids):
    with pytest.raises(ValueError, match="nominal"):
        Normalizer.fit(mock_root, [*nominal_ids[:2], faulty_ids[0]])


def test_faulty_label_rejected_even_without_index(tmp_path):
    write_run(tmp_path, generate_run("run_00000", seed=1, duration_s=1300,
                                     fault={"family": "bias", "target": "adcs.gyro_x", "t_onset": 1200.0,
                                            "t_end": 1300.0, "severity": 3.0, "profile": "step"}))
    with pytest.raises(ValueError, match="arıza"):
        Normalizer.fit(tmp_path, ["run_00000"])


def test_stats_independent_of_run_order(mock_root, nominal_ids, norm):
    again = Normalizer.fit(mock_root, list(reversed(nominal_ids[:3])))
    np.testing.assert_array_equal(again.offset, norm.offset)
    np.testing.assert_array_equal(again.scale, norm.scale)
    assert again.meta["runs_hash"] == norm.meta["runs_hash"]


def test_warmup_rows_excluded_from_stats(tmp_path):
    # Isınmadaki geçici dönem (yönelim yerleşmesi) ölçeği bozmamalı: t < 600 satırlarını bozmak hiçbir şeyi değiştirmez.
    run = generate_run("run_00000", seed=3, duration_s=1300)
    write_run(tmp_path / "a", run)
    run.telemetry.loc[run.telemetry["t"] < 600.0, "adcs.gyro_x"] += 50.0
    write_run(tmp_path / "b", run)
    a = Normalizer.fit(tmp_path / "a", ["run_00000"])
    b = Normalizer.fit(tmp_path / "b", ["run_00000"])
    np.testing.assert_array_equal(a.offset, b.offset)
    np.testing.assert_array_equal(a.scale, b.scale)
    assert a.meta["n_samples"] == 1300 - 600 and a.meta["warmup_s"] == 600.0


def test_meta_records_fit_runs_and_guards_eval_sets(mock_root, nominal_ids, norm):
    assert norm.meta["run_ids"] == sorted(nominal_ids[:3])
    assert "dataset_version" in norm.meta  # mock'ta manifest yok → None
    norm.check_not_fitted_on(nominal_ids[3:])
    with pytest.raises(ValueError, match="sızıntı"):
        norm.check_not_fitted_on([nominal_ids[3], nominal_ids[0]])


def test_duplicate_runs_rejected_by_fit(mock_root, nominal_ids):
    with pytest.raises(ValueError, match="tekrar"):
        Normalizer.fit(mock_root, [nominal_ids[0], nominal_ids[0]])


def test_irregular_time_axis_rejected(tmp_path):
    run = generate_run("run_00000", seed=4, duration_s=1300)
    run.telemetry = run.telemetry.drop(index=700).reset_index(drop=True)
    run.labels = run.labels.drop(index=700).reset_index(drop=True)
    write_run(tmp_path, run)
    with pytest.raises(ValueError, match="1 Hz"):
        Normalizer.fit(tmp_path, ["run_00000"])


def test_save_load_roundtrip(tmp_path, norm):
    norm.save(tmp_path / "norm.json")
    back = Normalizer.load(tmp_path / "norm.json")
    np.testing.assert_array_equal(back.offset, norm.offset)
    np.testing.assert_array_equal(back.scale, norm.scale)


# --- pencereleme (ML-03) -------------------------------------------------------------------------------------

def test_windows_are_end_aligned_and_use_no_future(mock_root, nominal_ids, norm):
    ds = WindowDataset(mock_root, nominal_ids[:1], norm, L=L, stride=8)
    raw = norm.transform(load_run(mock_root / "runs" / nominal_ids[0]).telemetry)
    for i in range(len(ds)):
        w = ds[i]
        e = int(w.t_end)  # mock: t = satır indeksi
        np.testing.assert_array_equal(w.x, raw[e - L + 1 : e + 1])
    # pencere bittikten sonraki veriyi değiştirmek o pencereyi değiştirmez
    w = ds[3]
    before = w.x.copy()
    run = ds.runs[0]
    run.x[int(w.t_end) + 1 :] += 100.0
    np.testing.assert_array_equal(ds[3].x, before)


def test_warmup_first_window_and_stride(mock_root, nominal_ids, norm):
    ds = WindowDataset(mock_root, nominal_ids[:2], norm, L=L, stride=8, warmup_s=600.0)
    ends = np.array([ds[i].t_end for i in range(len(ds))])
    assert ends.min() == 600.0 + L - 1  # pencereler ısınma örneği içermez (EVALUATION_PROTOCOL §1)
    per_run = [ends[[ds[i].run_id == r for i in range(len(ds))]] for r in nominal_ids[:2]]
    for e in per_run:
        assert e[0] == 600.0 + L - 1 and np.all(np.diff(e) == 8)
    big_l = WindowDataset(mock_root, nominal_ids[:1], norm, L=700, stride=8, warmup_s=600.0)
    assert big_l[0].t_end == 1299.0
    raw_t = load_run(mock_root / "runs" / nominal_ids[0]).telemetry["t"].to_numpy()
    e = int(ds[0].t_end)
    assert raw_t[e - L + 1] >= 600.0  # ilk satır ısınma sonrası


def test_window_never_spans_two_runs(mock_root, nominal_ids, norm):
    ds = WindowDataset(mock_root, nominal_ids[:2], norm, L=L, stride=1)
    for i in range(len(ds)):
        w = ds[i]
        assert w.x.shape == (L, len(CHANNEL_NAMES))
        assert int(w.t_end) - L + 1 >= 0


def test_label_is_the_label_at_window_end(mock_root, index, faulty_ids, norm):
    rid = faulty_ids[0]
    onset = float(index.set_index("run_id").loc[rid, "t_onset"])
    ds = WindowDataset(mock_root, [rid], norm, L=L, stride=1)
    for i in range(len(ds)):
        w = ds[i]
        assert w.y_active == int(w.t_end >= onset)  # mock arızası koşu sonuna kadar sürer
        assert (w.y_family > 0) == bool(w.y_active)


def test_iter_run_is_a_view_matching_getitem(mock_root, nominal_ids, norm):
    ds = WindowDataset(mock_root, nominal_ids[:1], norm, L=L, stride=1)
    view, meta = ds.iter_run(nominal_ids[0])
    assert view.shape == (len(ds), L, len(CHANNEL_NAMES))
    assert np.shares_memory(view, ds.runs[0].x)
    assert np.shares_memory(ds[0].x, ds.runs[0].x)
    assert ds[0].x.dtype == np.float32
    for i in (0, 17, len(ds) - 1):
        np.testing.assert_array_equal(view[i], ds[i].x)
        assert meta["t_end"].iloc[i] == ds[i].t_end


def test_iter_run_errors_and_short_runs(tmp_path, mock_root, nominal_ids, norm):
    ds = WindowDataset(mock_root, nominal_ids[:1], norm, L=L, stride=1)
    with pytest.raises(KeyError, match="yok"):
        ds.iter_run("run_99999")
    write_run(tmp_path, generate_run("run_00000", seed=5, duration_s=600 + L - 1))  # tek pencere bile sığmaz
    short = WindowDataset(tmp_path, ["run_00000"], norm, L=L, stride=1)
    view, meta = short.iter_run("run_00000")
    assert len(short) == 0 and view.shape == (0, L, len(CHANNEL_NAMES)) and len(meta) == 0


def test_arrays_copy_with_meta(mock_root, faulty_ids, norm):
    ds = WindowDataset(mock_root, faulty_ids, norm, L=L, stride=16)
    x, y, meta = ds.arrays()
    assert x.shape == (len(ds), L, len(CHANNEL_NAMES)) and x.dtype == np.float32
    assert len(y) == len(meta) == len(ds)
    assert set(meta["run_id"]) == set(faulty_ids)
    assert not np.shares_memory(x, ds.runs[0].x)


def test_deterministic(mock_root, nominal_ids, norm):
    a = WindowDataset(mock_root, nominal_ids[:2], norm, L=L, stride=8)
    b = WindowDataset(mock_root, nominal_ids[:2], norm, L=L, stride=8)
    for i in range(0, len(a), 13):
        np.testing.assert_array_equal(a[i].x, b[i].x)


# --- kural 1 ve 4 ----------------------------------------------------------------------------------------------

def test_disjoint_sets_and_overlap_detected():
    check_disjoint(train=["a", "b"], val=["c"], test=["d"])
    with pytest.raises(ValueError, match="sızıntı"):
        check_disjoint(train=["a", "b"], test=["b"])


def test_duplicate_runs_rejected(mock_root, nominal_ids, norm):
    with pytest.raises(ValueError, match="tekrar"):
        WindowDataset(mock_root, [nominal_ids[0], nominal_ids[0]], norm, L=L)


@pytest.mark.parametrize("bad", ["fault_active", "fault_family", "t", "truth.soc"])
def test_label_columns_cannot_be_inputs(bad):
    with pytest.raises(ValueError):
        select_channels(["adcs.gyro_x", bad])


def test_channel_subset_for_ablation(mock_root, nominal_ids, norm):
    subset = ["eps.bus_voltage", "th.t_batt"]
    ds = WindowDataset(mock_root, nominal_ids[:1], norm, L=L, channels=subset)
    full = WindowDataset(mock_root, nominal_ids[:1], norm, L=L)
    assert ds[0].x.shape == (L, 2)
    np.testing.assert_array_equal(ds[5].x, full[5].x[:, [CHANNEL_INDEX[c] for c in subset]])
