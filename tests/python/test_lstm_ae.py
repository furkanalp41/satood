"""T42 / ML-05: LSTM-AE ve ortak otokodlayıcı altyapısı (eğitim, skor, kanal ağırlıkları, kayıt)."""

from pathlib import Path

import numpy as np
import pandas as pd
import pytest

torch = pytest.importorskip("torch")  # `ml` ek paketi (uv sync --extra ml)

from satood.data import Normalizer, WindowDataset  # noqa: E402
from satood.io import load_run, write_run  # noqa: E402
from satood.mock import generate_run  # noqa: E402
from satood.models.autoencoder import VAR_FLOOR, AutoencoderDetector  # noqa: E402
from satood.models.lstm_ae import LSTMAutoencoder  # noqa: E402
from satood.schema_gen import CHANNEL_INDEX, CHANNEL_NAMES  # noqa: E402

L = 32
DURATION = 3000
ONSET = 1800.0
NOMINAL = [f"nom_{k}" for k in range(5)]
BIG_BIAS = {"family": "bias", "target": "adcs.gyro_x", "t_onset": ONSET, "t_end": float(DURATION),
            "severity": 200.0, "profile": "step"}
SMALL = {"model": {"hidden": 16, "latent": 8}, "max_epochs": 6, "batch_size": 128}


@pytest.fixture(scope="module")
def root(tmp_path_factory) -> Path:
    root = tmp_path_factory.mktemp("ae")
    for k, rid in enumerate(NOMINAL):
        write_run(root, generate_run(rid, seed=10 + k, duration_s=DURATION))
    write_run(root, generate_run("test_nom", seed=20, duration_s=DURATION))
    write_run(root, generate_run("test_flt", seed=21, duration_s=DURATION, fault=BIG_BIAS))
    return root


@pytest.fixture(scope="module")
def norm(root) -> Normalizer:
    return Normalizer.fit(root, NOMINAL)


@pytest.fixture(scope="module")
def train(root, norm) -> WindowDataset:
    return WindowDataset(root, NOMINAL, norm, L=L, stride=4)


@pytest.fixture(scope="module")
def test_ds(root, norm) -> WindowDataset:
    return WindowDataset(root, ["test_nom", "test_flt"], norm, L=L, stride=1)


@pytest.fixture(scope="module")
def det(train) -> LSTMAutoencoder:
    return LSTMAutoencoder(seed=0, **SMALL).fit(train)


def test_training_reduces_the_loss_and_keeps_the_best_epoch(det):
    val = [h["val"] for h in det.history]
    assert val[-1] < 0.6 * val[0]
    assert det.meta["best_val"] == pytest.approx(min(val))


def test_early_stopping_ends_a_stalled_run_and_restores_the_best_weights(train):
    # Büyük öğrenme oranında val kaybı salınır: sabır 1 ile koşu erken biter, en iyi dönemin ağırlıkları geri yüklenir.
    det = LSTMAutoencoder(seed=0, patience=1, **{**SMALL, "max_epochs": 40, "lr": 0.05}).fit(train)
    assert len(det.history) < 40
    idx = train.run_indices(det.meta["val_runs"])
    val_now = float(np.mean(det._channel_mse(train, idx, torch.device("cpu"), last=None)))
    assert val_now == pytest.approx(min(h["val"] for h in det.history), rel=1e-6)


def test_internal_validation_split_is_run_level(det, train):
    # §7.2 kural 1: aynı koşudan pencere hem eğitimde hem doğrulamada olamaz.
    assert det.meta["val_runs"] and det.meta["train_runs"]
    assert not set(det.meta["val_runs"]) & set(det.meta["train_runs"])
    assert sorted(det.meta["val_runs"] + det.meta["train_runs"]) == sorted(r.run_id for r in train.runs)


@pytest.mark.parametrize("m", [0, -3, 2.5, True])
def test_score_last_must_be_a_positive_integer(m):
    # x[:, -0:, :] bütün pencereyi döndürür: 0 verilirse skor sessizce bütün pencereden hesaplanırdı.
    with pytest.raises(ValueError, match="score_last"):
        LSTMAutoencoder(score_last=m)


def test_score_last_cannot_exceed_the_window(train):
    with pytest.raises(ValueError, match="pencere uzunluğunu"):
        LSTMAutoencoder(score_last=L + 1, **SMALL).fit(train)


def test_faulty_training_run_rejected(root, norm):
    ds = WindowDataset(root, [*NOMINAL[:2], "test_flt"], norm, L=L, stride=8)
    with pytest.raises(ValueError, match="arızalı"):
        LSTMAutoencoder(**SMALL).fit(ds)
    with pytest.raises(ValueError, match="arızalı"):  # arızalı doğrulama kümesi de reddedilir
        LSTMAutoencoder(**SMALL).fit(WindowDataset(root, NOMINAL[:3], norm, L=L), val=ds)


def test_same_seed_is_bit_identical_and_another_seed_differs(train, test_ds, det):
    again = LSTMAutoencoder(seed=0, **SMALL).fit(train)
    for k, v in det.net.state_dict().items():
        assert torch.equal(v, again.net.state_dict()[k]), k
    x = test_ds[100].x[None]
    assert again.score(x)[0] == det.score(x)[0]
    other = LSTMAutoencoder(seed=1, **SMALL).fit(train)
    assert other.score(x)[0] != det.score(x)[0]


def test_channel_weights_come_from_validation_error_with_a_floor(det, train):
    # w_c = 1 / max(val-nominal mean squared error of the last m steps, VAR_FLOOR): recompute independently.
    idx = train.run_indices(det.meta["val_runs"])
    x = np.stack([train[int(i)].x for i in idx])
    with torch.no_grad():
        err = ((det.net(torch.from_numpy(x)) - torch.from_numpy(x)) ** 2)[:, -det.config.score_last :, :]
    mse = err.double().mean(dim=(0, 1)).numpy()
    np.testing.assert_allclose(det.weights, 1.0 / np.maximum(mse, VAR_FLOOR), rtol=1e-4)
    assert det.weights.max() <= 1.0 / VAR_FLOOR  # a channel the net reconstructs perfectly is capped


def test_score_is_the_weighted_error_of_the_last_m_steps(det, test_ds):
    x = np.stack([test_ds[i].x for i in (0, 50, 900)])
    with torch.no_grad():
        err = ((det.net(torch.from_numpy(x)) - torch.from_numpy(x)) ** 2)[:, -det.config.score_last :, :].numpy()
    expected = (err * det.weights).mean(axis=(1, 2))
    np.testing.assert_allclose(det.score(x), expected, rtol=1e-5)


def test_window_score_does_not_depend_on_data_after_its_end(det, root, norm, tmp_path):
    # Nedensellik (EVALUATION_PROTOCOL §1): t_end'de biten pencerenin skoru t_end'den sonraki veriden bağımsız.
    base = WindowDataset(root, ["test_nom"], norm, L=L, stride=1)
    run = load_run(root / "runs" / "test_nom")
    run.telemetry.loc[run.telemetry["t"] > 2000.0, "adcs.gyro_x"] += 5.0
    write_run(tmp_path, run)
    changed = WindowDataset(tmp_path, ["test_nom"], norm, L=L, stride=1)
    a = det.score_run(base, "test_nom")
    b = det.score_run(changed, "test_nom")
    before = a["t_end"] <= 2000.0
    np.testing.assert_array_equal(a.loc[before, "score"], b.loc[before, "score"])
    assert (b.loc[~before, "score"].to_numpy() != a.loc[~before, "score"].to_numpy()).any()


def test_big_bias_scores_higher_than_nominal(det, test_ds):
    # Mock veride ayırt etme kabaca (gerçek veri T30'dan sonra); yalnız yön ve kaba büyüklük sınanır.
    df = pd.concat([det.score_run(test_ds, r) for r in ("test_nom", "test_flt")])
    faulty = df.loc[df["y_active"] == 1, "score"].mean()
    nominal = df.loc[df["y_active"] == 0, "score"].mean()
    assert faulty > 1.5 * nominal


def test_score_run_matches_the_detector_interface(det, test_ds):
    big = det.score_run(test_ds, "test_flt")
    small = det.score_run(test_ds, "test_flt", batch=7)
    # float32 sums depend on the batch composition: equal to ~1e-6, not bit for bit.
    np.testing.assert_allclose(big["score"], small["score"], rtol=1e-5)
    assert {"run_id", "t_end", "score", "y_active", "y_family"} <= set(big.columns)
    _, meta = test_ds.iter_run("test_flt")
    np.testing.assert_array_equal(big["t_end"], meta["t_end"])


def test_save_load_round_trip_and_dataset_guard(det, train, test_ds, root, norm, tmp_path):
    path = tmp_path / "lstm_ae.pt"
    det.save(path)
    back = LSTMAutoencoder.load(path, dataset=test_ds)
    x = np.stack([test_ds[i].x for i in (0, 500)])
    np.testing.assert_array_equal(back.score(x), det.score(x))
    assert back.config_dict() == det.config_dict() and back.meta == det.meta
    with pytest.raises(ValueError, match="kanal"):
        LSTMAutoencoder.load(path, dataset=WindowDataset(root, NOMINAL[:1], norm, L=L,
                                                          channels=["eps.bus_voltage", "th.t_batt"]))
    other_norm = Normalizer.fit(root, NOMINAL[:2])
    with pytest.raises(ValueError, match="normalizasyon"):
        LSTMAutoencoder.load(path, dataset=WindowDataset(root, NOMINAL[:1], other_norm, L=L))
    with pytest.raises(ValueError, match="lstm_ae modeli, other değil"):
        class Other(AutoencoderDetector):
            name = "other"
        Other.load(path)


class _Perfect(torch.nn.Module):
    """Reconstructs its input exactly (one dummy parameter so that the optimizer has something to hold)."""

    def __init__(self):
        super().__init__()
        self.p = torch.nn.Parameter(torch.zeros(1))

    def forward(self, x):
        return x + 0.0 * self.p


class _Zero(torch.nn.Module):
    def __init__(self):
        super().__init__()
        self.p = torch.nn.Parameter(torch.zeros(1))

    def forward(self, x):
        return 0.0 * x + self.p * 0.0


class _PerfectAE(AutoencoderDetector):
    name = "perfect_ae"

    def build(self, n_channels, window):
        return _Perfect()


def test_variance_floor_caps_the_weight_of_perfectly_reconstructed_channels(train, test_ds):
    # Zero validation error on every channel: without the floor every weight would be infinite; with it w = 1/floor.
    det = _PerfectAE(max_epochs=1, batch_size=512).fit(train)
    np.testing.assert_array_equal(det.weights, np.full(len(CHANNEL_NAMES), 1.0 / VAR_FLOOR))
    x = test_ds[300].x[None].copy()
    assert det.score(x)[0] == 0.0
    # Score formula with those weights: a net that outputs zeros has error x^2, so score = mean(x[-m:]^2) / floor.
    det.net = _Zero()
    m = det.config.score_last
    assert det.score(x)[0] == pytest.approx(float(np.mean(x[0, -m:, :].astype(np.float64) ** 2)) / VAR_FLOOR, rel=1e-5)


class _Noisy(torch.nn.Module):
    """A linear reconstruction behind a dropout layer: in training mode its output is random."""

    def __init__(self, n_channels):
        super().__init__()
        self.drop = torch.nn.Dropout(0.5)
        self.lin = torch.nn.Linear(n_channels, n_channels)

    def forward(self, x):
        return self.lin(self.drop(x))


class _NoisyAE(AutoencoderDetector):
    name = "noisy_ae"

    def build(self, n_channels, window):
        return _Noisy(n_channels)


def test_scores_and_weights_are_taken_with_dropout_off(train, test_ds, tmp_path):
    # #82 incelemesi: fit ağı eğitim modunda bırakıyordu; dropout'lu bir ağın skoru rastgele oluyor ve kayıttan
    # yüklenen kopyadan ayrılıyordu.
    det = _NoisyAE(max_epochs=2, batch_size=512).fit(train)
    assert not det.net.training
    x = np.stack([test_ds[i].x for i in (0, 500, 2000)])
    first = det.score(x)
    np.testing.assert_array_equal(det.score(x), first)
    idx = train.run_indices(det.meta["val_runs"])
    v = torch.from_numpy(np.stack([train[int(i)].x for i in idx]))
    with torch.no_grad():
        mse = ((det.net(v) - v) ** 2)[:, -det.config.score_last :, :].double().mean(dim=(0, 1)).numpy()
    np.testing.assert_allclose(det.weights, 1.0 / np.maximum(mse, VAR_FLOOR), rtol=1e-4)
    path = tmp_path / "noisy.pt"
    det.save(path)
    np.testing.assert_array_equal(_NoisyAE.load(path).score(x), first)
    det.net.train()  # a caller that leaves the net in training mode does not make the score random
    np.testing.assert_array_equal(det.score(x), first)


def test_channel_error_measurement_leaves_the_net_in_the_mode_it_found(train):
    det = _NoisyAE(max_epochs=1, batch_size=512).fit(train)
    for mode in (True, False):
        det.net.train(mode)
        det._channel_mse(train, np.arange(8), torch.device("cpu"), last=None)
        assert det.net.training is mode


def test_checkpoint_is_stored_on_the_cpu_and_opens_on_a_requested_device(det, test_ds, tmp_path):
    path = tmp_path / "lstm_ae.pt"
    det.save(path)
    body = torch.load(path, weights_only=True)
    assert all(v.device.type == "cpu" for v in body["state_dict"].values())
    # A record trained on a device this machine may not have (Apple MPS on Linux, #82): `device` opens it anyway and
    # the training record keeps the original device.
    body["config"]["device"] = "mps"
    torch.save(body, path)
    back = LSTMAutoencoder.load(path, device="cpu")
    assert back.config.device == "mps"
    assert next(back.net.parameters()).device.type == "cpu"
    x = np.stack([test_ds[i].x for i in (0, 500)])
    np.testing.assert_array_equal(back.score(x), det.score(x))


class _TailOnly(torch.nn.Module):
    """Exact on the last `m` steps, off by the parameter `p` (initially 1) everywhere else."""

    def __init__(self, m):
        super().__init__()
        self.m = m
        self.p = torch.nn.Parameter(torch.ones(1))

    def forward(self, x):
        off = torch.ones_like(x)
        off[:, -self.m :, :] = 0.0
        return x + self.p * off


class _TailAE(AutoencoderDetector):
    name = "tail_ae"

    def build(self, n_channels, window):
        return _TailOnly(self.config.score_last)

    def loss_last(self):
        return self.config.score_last


def test_loss_last_restricts_the_training_and_validation_loss_to_the_tail(train):
    # T43'ün maskeli varyantı yalnız son m adımı tahmin eder: kayıp diğer adımları sayarsa bu ağın kaybı 1 olur ve
    # parametresi değişir; yalnız kuyruk sayılırsa kayıp 0'dır ve gradyan yoktur.
    det = _TailAE(max_epochs=2, batch_size=512).fit(train)
    assert [h["train"] for h in det.history] == [0.0, 0.0]
    assert det.meta["best_val"] == 0.0
    assert det.net.p.item() == 1.0
    assert AutoencoderDetector().loss_last() is None  # varsayılan: bütün pencere


def test_constant_channel_change_does_not_blow_up_the_score(det, test_ds):
    # Nominalde sabit bir kanalda (ör. mock'ta fsw.mode) küçük bir değişim skoru taban sayesinde sınırlı artırır.
    j = CHANNEL_INDEX["fsw.mode"]
    x = test_ds[200].x[None].copy()
    bumped = x.copy()
    bumped[0, -1, j] += 0.1
    assert det.score(bumped)[0] - det.score(x)[0] < 0.1**2 / VAR_FLOOR / len(CHANNEL_NAMES) * 2


@pytest.mark.skipif(not torch.backends.mps.is_available(), reason="Apple MPS yok")
def test_trains_and_scores_on_apple_mps(train, test_ds):
    # MPS has no float64: every reduction must move to the CPU before converting.
    det = LSTMAutoencoder(device="mps", seed=0, **{**SMALL, "max_epochs": 1}).fit(train)
    assert np.isfinite(det.weights).all()
    assert np.isfinite(det.score(np.stack([test_ds[i].x for i in (0, 1)]))).all()
