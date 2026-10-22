import subprocess
import sys
from pathlib import Path

import numpy as np
import pandas as pd
import pytest

from satood.io import load_run, write_run
from satood.mock import generate_dataset, generate_run
from satood.schema_gen import CHANNEL_NAMES, FAULT_FAMILIES

ROOT = Path(__file__).resolve().parents[2]
FAULT = {"family": "bias", "target": "adcs.gyro_x", "t_onset": 2000.0, "t_end": 4000.0,
         "severity": 4.0, "profile": "step"}


def test_generated_schema_is_up_to_date():
    subprocess.run([sys.executable, str(ROOT / "scripts/gen_channels.py"), "--check"], check=True)


def test_mock_is_deterministic():
    a = generate_run("r", seed=3, duration_s=3000)
    b = generate_run("r", seed=3, duration_s=3000)
    pd.testing.assert_frame_equal(a.telemetry, b.telemetry)


def test_fault_only_changes_target_inside_window():
    nom = generate_run("n", seed=5, duration_s=6000)
    flt = generate_run("f", seed=5, duration_s=6000, fault=FAULT)
    diff = (nom.telemetry[CHANNEL_NAMES] != flt.telemetry[CHANNEL_NAMES])
    assert set(diff.columns[diff.any()]) == {"adcs.gyro_x"}
    changed_t = flt.telemetry["t"][diff["adcs.gyro_x"]]
    assert changed_t.min() >= FAULT["t_onset"] and changed_t.max() < FAULT["t_end"]
    lab = flt.labels
    active = lab["fault_active"] == 1
    assert lab.loc[active, "t"].min() == FAULT["t_onset"]
    assert (lab.loc[active, "fault_family"] == FAULT_FAMILIES["bias"]).all()
    assert (lab.loc[~active, "fault_family"] == 0).all()


@pytest.mark.parametrize("family", ["bias", "drift", "stuck", "noise", "scale", "intermittent"])
def test_every_sensor_family_alters_signal(family):
    nom = generate_run("n", seed=9, duration_s=6000)
    flt = generate_run("f", seed=9, duration_s=6000, fault={**FAULT, "family": family, "p": 0.05})
    assert not np.allclose(nom.telemetry["adcs.gyro_x"], flt.telemetry["adcs.gyro_x"])


def test_roundtrip_and_atomic_write(tmp_path):
    run = generate_run("run_00000", seed=1, duration_s=2000, fault=FAULT | {"t_onset": 1200.0, "t_end": 2000.0})
    write_run(tmp_path, run)
    assert not list((tmp_path / "runs").glob("*.tmp"))
    back = load_run(tmp_path / "runs" / "run_00000")
    np.testing.assert_allclose(back.telemetry[CHANNEL_NAMES].to_numpy(),
                               run.telemetry[CHANNEL_NAMES].to_numpy(), rtol=1e-6, atol=1e-9)
    with pytest.raises(FileExistsError):
        write_run(tmp_path, run)


def test_dataset_index(tmp_path):
    idx = pd.read_parquet(generate_dataset(tmp_path, n_nominal=2, n_faulty=3, seed=0, duration_s=4500))
    assert list(idx["kind"]) == ["nominal"] * 2 + ["faulty"] * 3
    assert idx["run_id"].is_unique
