"""T44 / ML-06: denetimli sınıflandırıcılar (1D-CNN, LSTM, GBDT) — etiketler, sızıntı, skor, teşhis, kayıt."""

from pathlib import Path

import numpy as np
import pandas as pd
import pytest

pytest.importorskip("sklearn")  # `classic` ek paketi

from sklearn.metrics import roc_auc_score  # noqa: E402

from satood.data import Normalizer, WindowDataset  # noqa: E402
from satood.io import load_run, write_run  # noqa: E402
from satood.mock import generate_run  # noqa: E402
from satood.models.base import (  # noqa: E402
    balanced_class_weights,
    family_codes,
    labelled_indices,
    log_odds_fault,
    stratified_run_split,
    supervised_split,
)
from satood.models.gbdt import GBDTClassifier  # noqa: E402
from satood.schema_gen import FAULT_FAMILIES  # noqa: E402

L = 32
DURATION = 2400
ONSET, END = 1300.0, 2000.0   # arıza koşu bitmeden kapanır → t_end ∈ [2000, 2031) "kuyruk" pencereleri
TARGET = "adcs.gyro_x"        # bütün aileler aynı kanalda: teşhis kanaldan değil imzadan öğrenilmeli
# Mock gyro'nun nominal salınımı ~100 σ_ref; şiddetler normalize uzayda belirgin arıza verecek kadar büyük.
SEVERITY = {"bias": 400.0, "drift": 600.0, "noise": 400.0}
SEEN = ("bias", "drift", "noise")
RUNS_PER_FAMILY = 8  # 2–3 koşuyla model aileyi değil koşuyu ezberler (koşuya özgü yörünge fazı)
NOMINAL = [f"nom_{k}" for k in range(8)]
FAULTY = [f"{f}_{k}" for f in SEEN for k in range(RUNS_PER_FAMILY)]
TEST_PER_FAMILY = 3  # mock koşuları birbirinden çok farklı (bazı koşularda gyro dinamiği 10 kat): tek koşu gürültülü
TEST = [f"t_{f}_{k}" for f in ("nom", *SEEN) for k in range(TEST_PER_FAMILY)]
# 8 ADCS kanalı: 50 kanal ve 24 arızalı koşuyla ağlar aileyi değil koşuyu ezberler (ilgisiz kanallardaki koşuya özgü
# örüntü; SUPERVISED.md "Sınırlamalar"). Gerçek veri kümesinde koşu sayısı yüzlerce.
CHANNELS = ["adcs.gyro_x", "adcs.gyro_y", "adcs.gyro_z", "adcs.rw1_speed", "adcs.att_err", "adcs.mag_x", "adcs.mag_y",
            "adcs.mag_z"]


def _fault(family: str, shift: float = 0.0) -> dict:
    """`shift`: eğitim koşularında başlangıç koşu başına kaydırılır (gerçek kampanyadaki gibi); sabit başlangıçta ağ
    arızayı değil koşunun o andaki nominal örüntüsünü ezberleyebilir."""
    return {"family": family, "target": TARGET, "t_onset": ONSET + shift, "t_end": END + shift,
            "severity": SEVERITY[family], "profile": "step"}


@pytest.fixture(scope="module")
def root(tmp_path_factory) -> Path:
    root = tmp_path_factory.mktemp("sup")
    for k, rid in enumerate(NOMINAL):
        write_run(root, generate_run(rid, seed=100 + k, duration_s=DURATION))
    for k, rid in enumerate(FAULTY):
        fault = _fault(rid.split("_")[0], shift=-40.0 * (k % RUNS_PER_FAMILY))
        write_run(root, generate_run(rid, seed=200 + k, duration_s=DURATION, fault=fault))
    for k, rid in enumerate(TEST):
        family = rid.split("_")[1]
        fault = None if family == "nom" else _fault(family)
        write_run(root, generate_run(rid, seed=300 + k, duration_s=DURATION, fault=fault))
    return root


@pytest.fixture(scope="module")
def norm(root) -> Normalizer:
    return Normalizer.fit(root, NOMINAL)


@pytest.fixture(scope="module")
def train(root, norm) -> WindowDataset:
    return WindowDataset(root, NOMINAL + FAULTY, norm, L=L, stride=4, channels=CHANNELS)


@pytest.fixture(scope="module")
def test_ds(root, norm) -> WindowDataset:
    return WindowDataset(root, TEST, norm, L=L, stride=1, channels=CHANNELS)


# --- etiketler ve sızıntı (torch'suz) ---------------------------------------------------------------------------------
def test_window_targets_count_fault_rows_inside_each_window(root, norm):
    ds = WindowDataset(root, ["bias_0"], norm, L=L, stride=1)
    fam, n_active = ds.window_targets()
    _, meta = ds.iter_run("bias_0")
    t = meta["t_end"].to_numpy()
    np.testing.assert_array_equal(fam, np.where((t >= ONSET) & (t < END), FAULT_FAMILIES["bias"], 0))
    # pencere [t − L + 1, t] ∩ [ONSET, END) satır sayısı
    expected = np.clip(np.minimum(t, END - 1) - np.maximum(t - L + 1, ONSET) + 1, 0, None)
    np.testing.assert_array_equal(n_active, expected)


def test_tail_windows_are_dropped_from_training(root, norm):
    # Karar 2: t_end nominal ama pencerede arızalı satır var → eğitime girmez; diğer her pencere girer.
    ds = WindowDataset(root, ["bias_0", "nom_0"], norm, L=L, stride=1)
    idx, y = labelled_indices(ds)
    _, meta = ds.iter_run("bias_0")
    t = meta["t_end"].to_numpy()
    tail = (t >= END) & (t < END + L - 1)
    assert len(idx) == len(ds) - tail.sum()
    kept_bias = idx[idx < len(t)]
    assert not tail[kept_bias].any()
    assert set(np.unique(y)) == {0, FAULT_FAMILIES["bias"]}


def test_balanced_class_weights_equalise_class_totals():
    y = np.array([0] * 90 + [1] * 9 + [2] * 1)
    w = balanced_class_weights(y, np.arange(3), clip=(0.0, np.inf))
    np.testing.assert_allclose(w * np.bincount(y), len(y) / 3)
    np.testing.assert_allclose(balanced_class_weights(y, np.arange(3)), np.clip(w, 0.1, 10.0))
    with pytest.raises(ValueError, match="örneği olmayan"):
        balanced_class_weights(y, np.arange(4))
    np.testing.assert_allclose(balanced_class_weights(y, np.arange(3), mode="sqrt"), np.clip(np.sqrt(w), 0.1, 10.0))
    np.testing.assert_array_equal(balanced_class_weights(y, np.arange(3), mode="none"), np.ones(3))
    with pytest.raises(ValueError, match="modu"):
        balanced_class_weights(y, np.arange(3), mode="focal")


def test_internal_validation_is_run_level_and_stratified_by_family(train):
    tr, va = stratified_run_split(train, 0.2, seed=0)
    assert not set(tr) & set(va) and sorted(tr + va) == sorted(r.run_id for r in train.runs)
    assert {r.split("_")[0] for r in va} == {"nom", *SEEN}  # her grup val'de temsil ediliyor


def test_log_odds_matches_one_minus_p_nominal_and_does_not_saturate():
    rng = np.random.default_rng(0)
    z = rng.normal(0, 3, (200, 4))
    p = np.exp(z) / np.exp(z).sum(axis=1, keepdims=True)
    np.testing.assert_allclose(log_odds_fault(z), np.log((1 - p[:, 0]) / p[:, 0]), rtol=1e-9, atol=1e-9)
    # p₀ ≈ 1 − e⁻³⁰ ve 1 − e⁻⁴⁰: float32'de 1 − p₀ ikisinde de 0, log-oran −30 ve −40 (ayırt edilir).
    s = log_odds_fault(np.array([[30.0, 0.0], [40.0, 0.0]]))
    np.testing.assert_allclose(s, [-30.0, -40.0])
    assert np.float32(1) - np.float32(1 / (1 + np.exp(-30.0))) == 0.0


# --- modeller ---------------------------------------------------------------------------------------------------------
def _make(kind: str, **kw):
    if kind == "gbdt":
        return GBDTClassifier(max_iter=60, **kw)
    pytest.importorskip("torch")
    from satood.models.supervised import CNN1DClassifier, LSTMClassifier

    small = {"max_epochs": 12, "batch_size": 128}
    if kind == "cnn1d":
        return CNN1DClassifier(model={"width": 16}, lr=1e-3, **small, **kw)
    return LSTMClassifier(model={"hidden": 24}, lr=3e-3, **small, **kw)


KINDS = ["gbdt", "cnn1d", "lstm"]


@pytest.fixture(scope="module", params=KINDS)
def fitted(request, train):
    return request.param, _make(request.param, seed=0).fit(train)


def test_forbidden_family_in_training_or_validation_is_rejected(root, norm, train):
    # §7.2 kural 3: OOD test ailesi (burada bias) hiçbir denetimli eğitim/val koşusunda bulunamaz.
    with pytest.raises(ValueError, match="kural 3"):
        GBDTClassifier().fit(train, forbidden_families=["bias"])
    clean = WindowDataset(root, NOMINAL[:4] + [r for r in FAULTY if not r.startswith("bias")], norm, L=L, stride=4)
    val = WindowDataset(root, NOMINAL[4:] + ["bias_0"], norm, L=L, stride=4)
    with pytest.raises(ValueError, match="kural 3"):
        GBDTClassifier().fit(clean, val=val, forbidden_families=[FAULT_FAMILIES["bias"]])
    with pytest.raises(ValueError, match="görülmemiş aile"):  # val'de eğitimde olmayan aile de hata
        GBDTClassifier().fit(clean, val=val)
    det = GBDTClassifier(max_iter=5).fit(clean, forbidden_families=["bias", "stuck"])
    assert det.meta["seen_families"] == [FAULT_FAMILIES["drift"], FAULT_FAMILIES["noise"]]
    assert det.meta["forbidden_families"] == sorted([FAULT_FAMILIES["bias"], FAULT_FAMILIES["stuck"]])


def _sneaky(root, rid, t_onset, t_end, seed):
    """Yasak ailenin hiçbir etiketli penceresi olmayan koşusu (pencere düzeyindeki bir denetim kaçırır)."""
    if not (root / "runs" / rid).exists():
        fault = {**_fault("bias"), "t_onset": t_onset, "t_end": t_end}
        write_run(root, generate_run(rid, seed=seed, duration_s=DURATION, fault=fault))
    return rid


def test_forbidden_family_is_checked_per_run_not_per_window(root, norm):
    # Kural 3 koşu düzeyinde: yasak ailenin koşusu nominal pencereleriyle de eğitime/val'e giremez. stride 4 ve
    # L = 32 ile pencere uçları t ≡ 3 (mod 4): [1300, 1303) hiçbir uca düşmüyor; [300, 400) tamamen ısınmada.
    between = _sneaky(root, "sneaky_between", 1300.0, 1303.0, seed=901)
    warmup = _sneaky(root, "sneaky_warmup", 300.0, 400.0, seed=902)
    clean = NOMINAL[:5] + [r for r in FAULTY if not r.startswith("bias")]
    for rid in (between, warmup):
        ds = WindowDataset(root, [*clean, rid], norm, L=L, stride=4, channels=CHANNELS)
        fam, _ = ds.window_targets()
        assert not (fam[ds.run_indices([rid])] == FAULT_FAMILIES["bias"]).any()  # pencere düzeyinde görünmez
        with pytest.raises(ValueError, match="kural 3"):
            GBDTClassifier(max_iter=5).fit(ds, forbidden_families=["bias"])
        val = WindowDataset(root, [NOMINAL[5], "drift_7", rid], norm, L=L, stride=4, channels=CHANNELS)
        with pytest.raises(ValueError, match="kural 3"):
            GBDTClassifier(max_iter=5).fit(WindowDataset(root, clean, norm, L=L, stride=4, channels=CHANNELS),
                                           val=val, forbidden_families=["bias"])


def test_internal_validation_runs_never_contribute_training_windows(train):
    # Kural 1: iç val koşularının hiçbir penceresi eğitimde değil; val pencereleri yalnız val koşularından.
    sp = supervised_split(train, None, (), 0.2, None, None, seed=0)
    val_windows = train.run_indices(sp.val_runs)
    assert np.intersect1d(sp.train_idx, val_windows).size == 0
    assert np.isin(sp.val_idx, val_windows).all() and sp.val_ds is train


def test_validation_without_fault_windows_and_unknown_family_codes_are_errors(root, norm, train):
    only_nominal = WindowDataset(root, NOMINAL[6:], norm, L=L, stride=4, channels=CHANNELS)
    clean = WindowDataset(root, NOMINAL[:6] + FAULTY, norm, L=L, stride=4, channels=CHANNELS)
    with pytest.raises(ValueError, match="arıza penceresi yok"):
        GBDTClassifier(max_iter=5).fit(clean, val=only_nominal)
    with pytest.raises(ValueError, match="bilinmeyen arıza ailesi kodu"):
        family_codes([99])


def test_classes_and_run_level_split_are_recorded(fitted, train):
    _, det = fitted
    assert det.classes.tolist() == [0, *sorted(FAULT_FAMILIES[f] for f in SEEN)]
    assert not set(det.meta["train_runs"]) & set(det.meta["val_runs"])


def test_diagnosis_never_answers_nominal(fitted, test_ds):
    # Karar 5: teşhis arıza sınıfları arasında; nominal pencerede bile bir arıza ailesi döner.
    _, det = fitted
    x = test_ds.iter_run("t_nom_0")[0][::50]
    assert set(det.diagnose(x)) <= set(det.classes[1:].tolist())


def test_detects_and_diagnoses_seen_families(fitted, test_ds):
    kind, det = fitted
    df = pd.concat([det.score_run(test_ds, r) for r in TEST])
    auroc = roc_auc_score(df["y_active"], df["score"])
    assert auroc > 0.9, (kind, auroc)
    flt = df[df["y_active"] == 1]
    view = np.concatenate([test_ds.iter_run(r)[0] for r in TEST])
    diag = det.diagnose(view[(df["y_active"] == 1).to_numpy()])
    truth = flt["y_family"].to_numpy()
    acc = np.mean([(diag[truth == f] == f).mean() for f in np.unique(truth)])  # aile başına ortalama (dengeli)
    assert acc > 0.6, (kind, acc)  # şans 1/3


def test_window_score_does_not_depend_on_data_after_its_end(fitted, root, norm, tmp_path):
    _, det = fitted
    base = WindowDataset(root, ["t_nom_0"], norm, L=L, stride=1, channels=CHANNELS)
    run = load_run(root / "runs" / "t_nom_0")
    run.telemetry.loc[run.telemetry["t"] > 1800.0, TARGET] += 5.0
    write_run(tmp_path, run)
    changed = WindowDataset(tmp_path, ["t_nom_0"], norm, L=L, stride=1, channels=CHANNELS)
    a, b = det.score_run(base, "t_nom_0"), det.score_run(changed, "t_nom_0")
    before = a["t_end"] <= 1800.0
    np.testing.assert_array_equal(a.loc[before, "score"], b.loc[before, "score"])
    assert (b.loc[~before, "score"].to_numpy() != a.loc[~before, "score"].to_numpy()).any()


def test_score_run_matches_the_detector_interface(fitted, test_ds):
    _, det = fitted
    big, small = det.score_run(test_ds, "t_drift_0"), det.score_run(test_ds, "t_drift_0", batch=7)
    np.testing.assert_allclose(big["score"], small["score"], rtol=1e-5, atol=1e-5)
    assert {"run_id", "t_end", "score", "y_active", "y_family"} <= set(big.columns)


def test_same_seed_is_bit_identical(fitted, train, test_ds):
    kind, det = fitted
    x = np.stack([test_ds[i].x for i in (0, 1500, 3000)])
    again = _make(kind, seed=0).fit(train)
    np.testing.assert_array_equal(again.score(x), det.score(x))


def test_save_load_round_trip_and_dataset_guard(fitted, test_ds, root, norm, tmp_path):
    _, det = fitted
    path = tmp_path / "model.bin"
    det.save(path)
    back = type(det).load(path, dataset=test_ds)
    x = np.stack([test_ds[i].x for i in (0, 2000)])
    np.testing.assert_array_equal(back.score(x), det.score(x))
    np.testing.assert_array_equal(back.diagnose(x), det.diagnose(x))
    np.testing.assert_array_equal(back.classes, det.classes)  # sınıf sırası (teşhis bütün pencerelerde ona bağlı)
    assert back.config_dict() == det.config_dict() and back.meta == det.meta
    with pytest.raises(ValueError, match="normalizasyon"):
        type(det).load(path, dataset=WindowDataset(root, NOMINAL[:1], Normalizer.fit(root, NOMINAL[:2]), L=L,
                                                                channels=CHANNELS))
    with pytest.raises(ValueError, match="kanal"):
        type(det).load(path, dataset=WindowDataset(root, NOMINAL[:1], norm, L=L))


def test_torch_training_reduces_the_validation_loss(fitted):
    kind, det = fitted
    if kind == "gbdt":
        assert 0 < det.meta["n_iter"] <= 60
        return
    val = [h["val"] for h in det.history]
    assert min(val) < 0.7 * val[0]
    assert det.meta["best_val"] == pytest.approx(min(val))
    p = det.predict_proba(np.zeros((3, L, len(det.meta["channels"])), np.float32))
    np.testing.assert_allclose(p.sum(axis=1), 1.0, rtol=1e-6)


def test_regularisation_settings_reach_the_network_and_optimizer(train):
    # Ezberlemeye karşı ayarlar (karar C): varsayılan 0, T47'de aranır. Bağlantı sınanır, etki değil.
    torch = pytest.importorskip("torch")
    from satood.models.supervised import CNN1DClassifier, LSTMClassifier

    for cls in (CNN1DClassifier, LSTMClassifier):
        net = cls(model={"dropout": 0.3}).build(len(CHANNELS), L, 4)
        assert [m.p for m in net.modules() if isinstance(m, torch.nn.Dropout)] == [0.3]
    one = {"model": {"width": 8}, "max_epochs": 1, "max_train": 2000, "seed": 0}
    plain = CNN1DClassifier(**one).fit(train)
    decayed = CNN1DClassifier(weight_decay=0.5, **one).fit(train)
    w0, w1 = (d.net.state_dict()["head.1.weight"] for d in (plain, decayed))
    assert w1.norm() < w0.norm()


def test_torch_models_keep_the_best_epoch_and_score_in_eval_mode(train):
    # En iyi dönem geri yüklenir (son dönem değil); logits() dropout'u kapatır (çağıran train() bıraksa da).
    pytest.importorskip("torch")
    import torch

    from satood.models.supervised import CNN1DClassifier

    det = CNN1DClassifier(model={"width": 8, "dropout": 0.5}, max_epochs=6, patience=6, lr=3e-2, max_train=3000,
                          seed=0).fit(train)
    sp = supervised_split(train, None, (), det.config.val_fraction, det.config.max_train, det.config.max_val, 0)
    w = torch.as_tensor(det.class_weights, dtype=torch.float32)
    assert det._val_loss(sp.val_ds, sp.val_idx, sp.y_val, w, torch.device("cpu")) == pytest.approx(
        det.meta["best_val"], rel=1e-6)
    x = np.stack([train[i].x for i in (0, 500, 1000)])
    ref = det.score(x)
    det.net.train()
    np.testing.assert_array_equal(det.score(x), ref)


def test_torch_load_on_another_device_and_config_is_not_shared(fitted, test_ds, tmp_path):
    kind, det = fitted
    if kind == "gbdt":
        return
    from satood.models.supervised import ClfConfig

    path = tmp_path / "m.bin"
    det.save(path)
    back = type(det).load(path, dataset=test_ds, device="cpu")
    assert next(back.net.parameters()).device.type == "cpu" and back.config.device == det.config.device
    shared = ClfConfig(max_epochs=3)
    a, b = type(det)(shared), type(det)(shared, max_epochs=7)
    assert (a.config.max_epochs, b.config.max_epochs, shared.max_epochs) == (3, 7, 3)
    with pytest.raises(ValueError, match="max_epochs"):
        type(det)(max_epochs=0).fit(test_ds)
