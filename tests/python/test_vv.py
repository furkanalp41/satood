"""T1A: nominal koşu akıl sağlığı kontrolleri (satood.vv). Her kontrol, onu bozan küçük bir telemetri değişikliğini
yakalamalı; gerçek koşu (satood_run derlenmişse) bütün kontrolleri geçmeli."""

import math

import numpy as np
import pandas as pd
import pytest

from satood import vv
from satood.schema_gen import CHANNEL_NAMES


@pytest.fixture(scope="module")
def host_run() -> pd.DataFrame:
    if not vv.SATOOD_RUN.exists():
        pytest.skip("build/cpp/satood_run yok (make test-cpp)")
    return vv.run_host(11400.0)


def failing(df: pd.DataFrame) -> set[str]:
    return {c.name for c in vv.sanity_checks(df) if not c.ok}


def test_analytic_eclipse_fraction_by_hand():
    # beta = 0, 500 km: arccos(sqrt(h^2 + 2Rh) / (R + h)) / pi = arccos(0.3743) / pi = 0.3779
    r = vv.R_EARTH + vv.ALTITUDE
    expected = math.acos(math.sqrt(vv.ALTITUDE**2 + 2 * vv.R_EARTH * vv.ALTITUDE) / r) / math.pi
    assert vv.analytic_eclipse_fraction(0.0) == pytest.approx(expected)
    assert expected == pytest.approx(0.3779, abs=1e-4)
    assert vv.analytic_eclipse_fraction(75.0) == 0.0  # beyond beta* ~ 68 deg: no umbra
    assert vv.orbit_period() == pytest.approx(5677.0, abs=1.0)


def test_nominal_host_run_passes_every_check(host_run):
    checks = vv.sanity_checks(host_run)
    assert len(checks) >= 12
    assert not failing(host_run), vv.checks_frame(checks).to_string()


def test_each_check_catches_its_violation(host_run):
    dark = (host_run["adcs.sun_valid"] == 0).to_numpy()
    one_row = lambda t: (host_run["t"] == t).to_numpy()  # noqa: E731
    everywhere = np.ones(len(host_run), dtype=bool)

    def broken(channel: str, rows: np.ndarray, value: float) -> set[str]:
        df = host_run.copy()
        df.loc[rows, channel] = value
        return failing(df)

    imaging = (host_run["pl.state"] == 2).to_numpy()
    for panel in ["sa_px", "sa_py", "sa_my", "sa_dep"]:
        assert f"tutulmada eps.{panel}_current ≈ 0" in broken(f"eps.{panel}_current", dark, 0.5)
    assert "SoC tahmini aralıkta" in broken("eps.batt_soc_est", one_row(4000.0), 0.2)
    assert "görüntülemede faydalı yük akımı ↑" in broken("eps.payload_current", imaging, 0.06)
    assert "nominalde SAFE yok" in broken("fsw.mode", one_row(5000.0), 2)
    assert "görüntüleme yalnız güneşte" in broken("pl.state", dark, 2)
    assert "bus gerilimi > 6,6 V (FSW limiti)" in broken("eps.bus_voltage", one_row(4000.0), 6.5)
    assert "ısıtıcı doymamış" in broken("th.heater_on", everywhere, 1.0)
    assert "bütün kanallar aralıkta (ısınma sonrası)" in broken("th.t_obc", one_row(3000.0), -20.0)
    assert "tutulma oranı (sun_valid)" in broken("adcs.sun_valid", everywhere, 1.0)
    assert "geçiş sonunda tampon boş" in broken("pl.buffer_fill", everywhere, 0.2)


def test_every_check_has_a_violation_test(host_run):
    # The list above must cover every check sanity_checks() returns (Furkan's #76 review, note 3).
    import inspect
    source = inspect.getsource(test_each_check_catches_its_violation)
    names = {c.name for c in vv.sanity_checks(host_run)}
    covered = {n for n in names if f'"{n}"' in source} | {
        f"tutulmada eps.{p}_current ≈ 0" for p in ["sa_px", "sa_py", "sa_my", "sa_dep"]}
    assert names <= covered, names - covered


def test_thermal_table_smooths_sensor_noise():
    # A 0.1 K-noise sine of amplitude 5 K: the table's extremes are the sine's, not the noise tails.
    t = np.arange(20000.0)
    rng = np.random.default_rng(0)
    df = pd.DataFrame({"t": t, "th.heater_on": (t % 100 < 30).astype(float)})
    for ch in vv.THERMAL_NODES:
        df[ch] = 5.0 * np.sin(2 * np.pi * t / 5677.0) + rng.normal(0.0, 0.1, len(t))
    table = vv.thermal_table(df, last_s=11354)
    assert table.loc["th.t_obc", "max"] == pytest.approx(5.0, abs=0.1)
    assert table.loc["th.t_obc", "min"] == pytest.approx(-5.0, abs=0.1)
    assert table.loc["heater_duty", "min"] == pytest.approx(0.3, abs=0.01)


def test_columns_match_the_channel_schema(host_run):
    assert list(host_run.columns) == ["t", *CHANNEL_NAMES]
