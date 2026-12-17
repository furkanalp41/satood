"""T43 / ML-05: Transformer-AE (darboğazlı ve maskeli varyant). Ortak altyapı testleri test_lstm_ae.py'de."""

import math
from pathlib import Path

import numpy as np
import pandas as pd
import pytest

torch = pytest.importorskip("torch")  # `ml` ek paketi (uv sync --extra ml)

from satood.data import Normalizer, WindowDataset  # noqa: E402
from satood.io import load_run, write_run  # noqa: E402
from satood.mock import generate_run  # noqa: E402
from satood.models.autoencoder import AEConfig  # noqa: E402
from satood.models.lstm_ae import LSTMAutoencoder  # noqa: E402
from satood.models.transformer_ae import TransformerAutoencoder, positional_encoding  # noqa: E402

L = 32
DURATION = 3000
ONSET = 1800.0
NOMINAL = [f"nom_{k}" for k in range(5)]
BIG_BIAS = {"family": "bias", "target": "adcs.gyro_x", "t_onset": ONSET, "t_end": float(DURATION),
            "severity": 200.0, "profile": "step"}
TINY = {"d_model": 16, "heads": 2, "layers": 1, "ff": 32, "latent": 8}
SMALL = {"max_epochs": 6, "batch_size": 128}
VARIANTS = ("bottleneck", "masked")


@pytest.fixture(scope="module")
def root(tmp_path_factory) -> Path:
    root = tmp_path_factory.mktemp("tae")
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


def make(variant: str, seed: int = 0, **extra) -> TransformerAutoencoder:
    return TransformerAutoencoder(seed=seed, model={**TINY, "variant": variant}, **{**SMALL, **extra})


@pytest.fixture(scope="module")
def dets(train) -> dict[str, TransformerAutoencoder]:
    return {v: make(v).fit(train) for v in VARIANTS}


@pytest.fixture(params=VARIANTS)
def det(request, dets) -> TransformerAutoencoder:
    return dets[request.param]


def windows(ds: WindowDataset, idx) -> np.ndarray:
    return np.stack([ds[i].x for i in idx])


def test_training_reduces_the_loss_and_keeps_the_best_epoch(det):
    val = [h["val"] for h in det.history]
    assert val[-1] < 0.8 * val[0]
    assert det.meta["best_val"] == pytest.approx(min(val))


def test_same_seed_is_bit_identical_and_another_seed_differs(det, train, test_ds):
    variant = det.config.model["variant"]
    again = make(variant).fit(train)
    for k, v in det.net.state_dict().items():
        assert torch.equal(v, again.net.state_dict()[k]), k
    x = test_ds[100].x[None]
    assert again.score(x)[0] == det.score(x)[0]
    assert make(variant, seed=1).fit(train).score(x)[0] != det.score(x)[0]


def test_dropout_is_off_when_scoring(det, test_ds, tmp_path):
    # Varsayılan dropout 0,1. Skor eğitim modunda alınsaydı her çağrıda değişir ve kayıttan yüklenen kopyadan
    # ayrılırdı (#82 incelemesinde ortak sınıfta bulunan hata).
    assert det.config.model["dropout"] > 0
    x = windows(test_ds, (0, 500, 2000))
    first = det.score(x)
    np.testing.assert_array_equal(det.score(x), first)
    assert not det.net.training
    path = tmp_path / "tae.pt"
    det.save(path)
    np.testing.assert_array_equal(TransformerAutoencoder.load(path).score(x), first)


def test_save_load_round_trip_restores_the_variant(det, test_ds, tmp_path):
    path = tmp_path / "tae.pt"
    det.save(path)
    back = TransformerAutoencoder.load(path, dataset=test_ds)
    assert back.config_dict() == det.config_dict() and back.meta == det.meta
    assert type(back.net) is type(det.net)
    with pytest.raises(ValueError, match="transformer_ae modeli, lstm_ae değil"):
        LSTMAutoencoder.load(path)


def test_window_score_does_not_depend_on_data_after_its_end(det, root, norm, tmp_path):
    # Nedensellik (EVALUATION_PROTOCOL §1): dikkat pencerenin içinde iki yöne bakar, ama pencere t_end'de biter.
    base = WindowDataset(root, ["test_nom"], norm, L=L, stride=1)
    run = load_run(root / "runs" / "test_nom")
    run.telemetry.loc[run.telemetry["t"] > 2000.0, "adcs.gyro_x"] += 5.0
    write_run(tmp_path, run)
    changed = WindowDataset(tmp_path, ["test_nom"], norm, L=L, stride=1)
    a = det.score_run(base, "test_nom")
    b = det.score_run(changed, "test_nom", batch=len(a))
    before = (a["t_end"] <= 2000.0).to_numpy()
    # float32 toplamları parti bileşimine bağlı (~1e-6); değişen satırlar aynı partide olduğu için bit-aynı beklenmez.
    np.testing.assert_allclose(a.loc[before, "score"], b.loc[before, "score"], rtol=1e-5)
    assert (np.abs(b.loc[~before, "score"].to_numpy() / a.loc[~before, "score"].to_numpy() - 1.0) > 1e-3).any()


def test_big_bias_scores_higher_than_nominal(det, test_ds):
    df = pd.concat([det.score_run(test_ds, r) for r in ("test_nom", "test_flt")])
    faulty = df.loc[df["y_active"] == 1, "score"].mean()
    nominal = df.loc[df["y_active"] == 0, "score"].mean()
    assert faulty > 1.5 * nominal


def test_score_run_matches_the_detector_interface(det, test_ds):
    big = det.score_run(test_ds, "test_flt")
    small = det.score_run(test_ds, "test_flt", batch=7)
    np.testing.assert_allclose(big["score"], small["score"], rtol=1e-4)
    assert {"run_id", "t_end", "score", "y_active", "y_family"} <= set(big.columns)


# --- darboğazlı varyant ------------------------------------------------------------------------------------------

def test_bottleneck_output_depends_on_the_window_only_through_the_latent(dets, test_ds):
    net = dets["bottleneck"].net
    x = torch.from_numpy(windows(test_ds, (0, 700)))
    with torch.no_grad():
        z = net.encode(x)
        assert z.shape == (2, TINY["latent"])
        assert torch.equal(net(x), net.decode(z))
        # Pencere bilgisi z dışında bir yoldan sızmıyor: z'ler değiştirilince çıktılar da yer değiştirir.
        assert torch.allclose(net.decode(z.flip(0)), net(x).flip(0), atol=1e-6)
        # Konum kodu iki yerde de gerekli: onsuz enkoder adımların sırasını göremez (ortalama sıradan bağımsızdır),
        # dekoder de her konuma aynı satırı yazar.
        assert not torch.allclose(net.encode(x.flip(1)), z, atol=1e-4)
        out = net.decode(z)
        assert not torch.allclose(out[:, 0, :], out[:, -1, :], atol=1e-4)
    assert dets["bottleneck"].loss_last() is None  # kayıp bütün pencerede


def test_bottleneck_does_not_learn_the_identity(dets, test_ds):
    # Görülmemiş büyük bir sıçramayı kopyalayamaz: son adıma eklenen 10 birimin en az yarısı hatada kalır.
    net = dets["bottleneck"].net
    x = torch.from_numpy(windows(test_ds, (300,)).copy())
    j = 3
    bumped = x.clone()
    bumped[0, -1, j] += 10.0
    with torch.no_grad():
        residual = (net(bumped) - bumped)[0, -1, j].abs().item()
    assert residual > 5.0


# --- maskeli varyant ---------------------------------------------------------------------------------------------

def test_masked_variant_predicts_the_last_steps_without_seeing_them(dets, test_ds):
    det = dets["masked"]
    m = det.config.score_last
    assert det.loss_last() == m and det.net.masked_steps == m
    x = torch.from_numpy(windows(test_ds, (0, 700)).copy())
    changed = x.clone()
    changed[:, -m:, :] += 3.0
    with torch.no_grad():
        # Maskelenen adımlar girdiden hiç okunmaz: değerleri değişse de çıktının tamamı aynı kalır ...
        assert torch.equal(det.net(x), det.net(changed))
        # ... önceki adımlar ise okunur.
        earlier = x.clone()
        earlier[:, : -m, :] += 3.0
        assert not torch.allclose(det.net(x)[:, -m:, :], det.net(earlier)[:, -m:, :], atol=1e-3)
        # Maske belirteci her adımda aynıdır; tahminleri birbirinden ayıran konum kodudur.
        out = det.net(x)
        assert not torch.allclose(out[:, -1, :], out[:, -2, :], atol=1e-6)


def test_masked_training_loss_covers_only_the_masked_steps(dets, train):
    # Maskelenmeyen adımların çıktısı eğitilmez; kayıp onları sayarsa doğrulama kaybı kat kat büyür.
    det = dets["masked"]
    idx = train.run_indices(det.meta["val_runs"])
    tail = float(np.mean(det._channel_mse(train, idx, torch.device("cpu"), last=det.config.score_last)))
    assert tail == pytest.approx(det.meta["best_val"], rel=1e-6)


def test_masked_steps_must_fit_in_the_window(train):
    with pytest.raises(ValueError, match="pencereden"):
        make("masked", score_last=L).fit(train)


# --- yapılandırma ------------------------------------------------------------------------------------------------

def test_defaults_match_the_design_decisions(train):
    det = TransformerAutoencoder()
    # Ana tablo darboğazlı varyantı kullanır ve darboğaz LSTM-AE ile aynı genişliktedir (karar: Furkan, 2026-12-11).
    assert det.config.model["variant"] == "bottleneck"
    assert det.config.model["latent"] == LSTMAutoencoder().config.model["latent"]
    assert det.name == "transformer_ae" and not det.supervised
    net = TransformerAutoencoder(model={**TINY, "dropout": 0.25}).build(len(train.channels), L)
    rates = {m.p for m in net.modules() if isinstance(m, torch.nn.Dropout)}
    assert rates == {0.25}


def test_invalid_model_settings_are_rejected():
    with pytest.raises(ValueError, match="variant"):
        TransformerAutoencoder(model={"variant": "causal"})
    with pytest.raises(ValueError, match="bölünmeli"):
        TransformerAutoencoder(model={"d_model": 30, "heads": 4})
    with pytest.raises(TypeError, match="hidden"):
        TransformerAutoencoder(model={"hidden": 64})  # LSTM-AE'nin ayarı


def test_positional_encoding_is_distinct_per_step_and_bounded():
    pe = positional_encoding(128, 64)
    assert pe.shape == (128, 64) and pe.abs().max() <= 1.0
    assert torch.unique(pe, dim=0).shape[0] == 128
    assert positional_encoding(5, 7).shape == (5, 7)  # tek boyutta da çalışır
    # Bilinen değerler (Vaswani vd. 2017): pe[t, 2i] = sin(t / 10000^(2i/d)), pe[t, 2i+1] = cos(aynı açı).
    d = 64
    assert pe[0, 0] == 0.0 and pe[0, 1] == 1.0
    assert pe[1, 0].item() == pytest.approx(math.sin(1.0), rel=1e-6)
    assert pe[1, 1].item() == pytest.approx(math.cos(1.0), rel=1e-6)
    assert pe[1, 2].item() == pytest.approx(math.sin(10000.0 ** (-2 / d)), rel=1e-6)
    assert pe[7, 33].item() == pytest.approx(math.cos(7.0 * 10000.0 ** (-32 / d)), rel=1e-5)


def test_model_settings_precedence_is_defaults_then_config_then_explicit():
    # Kayıttan gelen yapılandırma (`AEConfig.model`) varsayılanları ezer; açık verilen `model=` ikisini de ezer.
    # (T42'de aynı öncelik ters olduğunda kayıttaki ayarlar yüklemede kayboluyordu.)
    saved = AEConfig(model={"latent": 8, "layers": 1})
    det = TransformerAutoencoder(saved)
    assert (det.config.model["latent"], det.config.model["layers"], det.config.model["d_model"]) == (8, 1, 64)
    det = TransformerAutoencoder(AEConfig(model={"latent": 8, "layers": 1}), model={"latent": 16})
    assert (det.config.model["latent"], det.config.model["layers"]) == (16, 1)
