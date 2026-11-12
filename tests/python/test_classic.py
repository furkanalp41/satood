"""T41 / ML-04: pencere öznitelikleri, limit kontrolü, Isolation Forest, OC-SVM ve ortak dedektör arayüzü."""

from pathlib import Path

import numpy as np
import pandas as pd
import pytest

pytest.importorskip("sklearn")  # `classic` ek paketi (CI: uv sync --extra classic)

from sklearn.metrics import roc_auc_score  # noqa: E402

from satood.data import Normalizer, WindowDataset  # noqa: E402
from satood.io import write_run  # noqa: E402
from satood.mock import generate_run  # noqa: E402
from satood.models import (  # noqa: E402
    FEATURES,
    IsolationForestDetector,
    LimitCheck,
    OneClassSVMDetector,
    feature_names,
    nominal_training_windows,
    window_features,
)
from satood.models.base import nominal_training_features  # noqa: E402
from satood.models.classic import FEATURE_SD_FLOOR  # noqa: E402
from satood.schema_gen import CHANNEL_INDEX, CHANNEL_NAMES  # noqa: E402

L = 32
DURATION = 3000
ONSET = 1800.0
# Mock'ta gyro'nun nominal salınımı ~100 σ_ref (genlik kanal aralığının 1/4'ü; aralık T19'da dönüşleri kapsayacak
# şekilde ±0,1 rad/s oldu); 400 σ_ref bias ≈ 4 nominal std (normalize uzayda belirgin bir arıza).
BIG_BIAS = {"family": "bias", "target": "adcs.gyro_x", "t_onset": ONSET, "t_end": float(DURATION),
            "severity": 400.0, "profile": "step"}


@pytest.fixture(scope="module")
def root(tmp_path_factory) -> Path:
    root = tmp_path_factory.mktemp("classic")
    for k in range(4):
        write_run(root, generate_run(f"nom_{k}", seed=10 + k, duration_s=DURATION))
    write_run(root, generate_run("test_nom", seed=20, duration_s=DURATION))
    write_run(root, generate_run("test_flt", seed=21, duration_s=DURATION, fault=BIG_BIAS))
    return root


@pytest.fixture(scope="module")
def norm(root) -> Normalizer:
    return Normalizer.fit(root, [f"nom_{k}" for k in range(4)])


@pytest.fixture(scope="module")
def train(root, norm) -> WindowDataset:
    return WindowDataset(root, [f"nom_{k}" for k in range(4)], norm, L=L, stride=4)


@pytest.fixture(scope="module")
def test_ds(root, norm) -> WindowDataset:
    return WindowDataset(root, ["test_nom", "test_flt"], norm, L=L, stride=1)


def scores_and_labels(det, ds) -> tuple[np.ndarray, np.ndarray]:
    frames = [det.score_run(ds, rid) for rid in ("test_nom", "test_flt")]
    df = pd.concat(frames)
    return df["score"].to_numpy(), df["y_active"].to_numpy().astype(bool)


# --- öznitelikler -------------------------------------------------------------------------------------------------

def test_features_by_hand():
    const = np.full((1, 5, 2), 3.0)
    f = window_features(const).reshape(len(FEATURES), 2)  # [öznitelik, kanal]
    np.testing.assert_allclose(f[FEATURES.index("mean")], [3, 3])
    for name in ("std", "slope", "diff_std"):
        np.testing.assert_allclose(f[FEATURES.index(name)], [0, 0], atol=1e-7)
    ramp = (0.5 * np.arange(5.0))[None, :, None]  # 0, 0.5, ..., 2
    g = window_features(ramp)[0]
    assert g[FEATURES.index("slope")] == pytest.approx(0.5)
    assert g[FEATURES.index("diff_std")] == pytest.approx(0.0, abs=1e-7)
    assert (g[FEATURES.index("min")], g[FEATURES.index("max")]) == (0.0, 2.0)
    assert g[FEATURES.index("std")] == pytest.approx(np.std(0.5 * np.arange(5.0)))


def test_feature_layout():
    x = np.random.default_rng(0).normal(size=(3, 8, 4)).astype(np.float32)
    f = window_features(x)
    assert f.shape == (3, 6 * 4) and f.dtype == np.float32
    names = feature_names(["a", "b", "c", "d"])
    assert names[1] == "mean:b" and names[4 + 2] == "std:c"
    np.testing.assert_allclose(f[:, 4 * FEATURES.index("max") + 3], x[:, :, 3].max(axis=1))


# --- limit kontrolü ------------------------------------------------------------------------------------------------

def test_limit_check_scores_overshoot_of_last_sample_only(train):
    det = LimitCheck(margin=0.0).fit(train)
    c = len(CHANNEL_NAMES)
    det.lo, det.hi = np.full(c, -1.0), np.full(c, 1.0)
    x = np.zeros((3, L, c))
    x[1, -1, 5] = 1.7   # son örnekte 0.7 taşma
    x[2, 0, 5] = 99.0   # pencerenin geçmişinde taşma → skoru etkilemez
    x[2, -1, 9] = -1.25
    np.testing.assert_allclose(det.score(x), [0.0, 0.7, 0.25])


def test_limit_bounds_from_train_with_margin(train):
    tight = LimitCheck(margin=0.0).fit(train)
    wide = LimitCheck(margin=0.1).fit(train)
    np.testing.assert_allclose(wide.hi - wide.lo, 1.2 * (tight.hi - tight.lo))
    x_train = nominal_training_windows(train)
    assert tight.score(x_train).max() == 0.0  # eğitim verisi sınırların içinde


# --- eğitim kuralları -----------------------------------------------------------------------------------------------

@pytest.mark.parametrize("det", [LimitCheck(), IsolationForestDetector(n_estimators=10), OneClassSVMDetector()])
def test_fit_rejects_faulty_windows(root, norm, det):
    with pytest.raises(ValueError, match="arızalı"):
        det.fit(WindowDataset(root, ["nom_0", "test_flt"], norm, L=L, stride=8))


@pytest.mark.parametrize("det", [LimitCheck(), IsolationForestDetector(n_estimators=10), OneClassSVMDetector()])
def test_fault_rows_between_window_ends_rejected(tmp_path, norm, det):
    # stride 8'de bitişler 631, 639, …, 999, 1007: 1001–1003'teki arıza satırları hiçbir bitişe denk gelmez ama
    # pencerelerin içine girer. Koşu düzeyindeki denetim bunu yakalamalı (bitiş etiketleri yakalamaz).
    flt = {**BIG_BIAS, "t_onset": 1001.0, "t_end": 1004.0}
    write_run(tmp_path, generate_run("sneaky", seed=30, duration_s=DURATION, fault=flt))
    ds = WindowDataset(tmp_path, ["sneaky"], norm, L=L, stride=8)
    assert not ds.labels().any()  # bitiş etiketleri temiz görünüyor
    with pytest.raises(ValueError, match="arızalı"):
        det.fit(ds)


def test_batched_features_match_unbatched(train):
    a = nominal_training_features(train, window_features, max_windows=60, seed=2, batch=7)
    b = window_features(nominal_training_windows(train, max_windows=60, seed=2))
    np.testing.assert_array_equal(a, b)


def test_ocsvm_std_floor_for_constant_features(train):
    svm = OneClassSVMDetector(max_train=200).fit(train)
    assert svm.sd.min() >= FEATURE_SD_FLOOR


def test_subsample_selects_before_copy_and_is_seeded(train):
    a = nominal_training_windows(train, max_windows=50, seed=3)
    b = nominal_training_windows(train, max_windows=50, seed=3)
    assert a.shape == (50, L, len(CHANNEL_NAMES))
    np.testing.assert_array_equal(a, b)
    svm = OneClassSVMDetector(max_train=100).fit(train)
    assert svm.n_train == 100


# --- ayırt etme + arayüz -------------------------------------------------------------------------------------------

# Tek kanallı arıza 300 öznitelikten yalnız 6'sını etkiler; IF her bölmede rastgele öznitelik seçtiği için seyrelir
# (ölçülen AUROC tohuma göre 0,87–0,95). OC-SVM standartlaştırılmış bütün özniteliklere bakar (0,97), limit 1,0.
@pytest.mark.parametrize(("make", "min_auroc"), [(lambda: IsolationForestDetector(n_estimators=100, seed=0), 0.8),
                                                 (lambda: OneClassSVMDetector(max_train=2000, seed=0), 0.9)])
def test_big_bias_windows_score_higher(train, test_ds, make, min_auroc):
    det = make().fit(train)
    s, y = scores_and_labels(det, test_ds)
    assert roc_auc_score(y, s) > min_auroc


def test_limit_check_catches_out_of_range_bias(train, test_ds):
    det = LimitCheck().fit(train)
    s, y = scores_and_labels(det, test_ds)
    assert roc_auc_score(y, s) > 0.9


def test_deterministic_with_seed(train, test_ds):
    a = IsolationForestDetector(n_estimators=50, seed=7).fit(train).score_run(test_ds, "test_flt")
    b = IsolationForestDetector(n_estimators=50, seed=7).fit(train).score_run(test_ds, "test_flt")
    pd.testing.assert_frame_equal(a, b)


def test_score_run_aligned_with_windows_and_batch_independent(train, test_ds):
    det = IsolationForestDetector(n_estimators=30, seed=1).fit(train)
    big = det.score_run(test_ds, "test_flt")
    small = det.score_run(test_ds, "test_flt", batch=7)
    np.testing.assert_allclose(big["score"], small["score"])
    _, meta = test_ds.iter_run("test_flt")
    np.testing.assert_array_equal(big["t_end"], meta["t_end"])
    assert big["t_end"].iloc[0] == 600.0 + L - 1 and (big["run_id"] == "test_flt").all()
    w = test_ds[len(test_ds) - 1]  # son pencere = test_flt'nin son penceresi
    assert det.score(w.x[None])[0] == pytest.approx(big["score"].iloc[-1])


def test_label_columns_not_in_feature_input():
    assert "fault_active" not in CHANNEL_INDEX


def test_empty_training_set_rejected(root, norm):
    empty = WindowDataset(root, [], norm, L=L)
    for det in (LimitCheck(), IsolationForestDetector(n_estimators=5), OneClassSVMDetector()):
        with pytest.raises(ValueError, match="boş"):
            det.fit(empty)
