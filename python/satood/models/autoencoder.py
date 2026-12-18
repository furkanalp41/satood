"""Ortak otokodlayıcı dedektörü (T42 LSTM-AE, T43 Transformer-AE — ARCHITECTURE §7.3, ML-05).

Yalnız train-nominal pencerelerle eğitilen bir ağ pencereyi yeniden kurar; arızalı pencerede yeniden kurma hatası
büyür. Bu modül ağdan bağımsız olan her şeyi taşır; alt sınıf yalnız `build(n_channels, window) -> torch.nn.Module`
verir (girdi ve çıktı `[B, L, C]`).

Ağ **değerlendirme modunda** skorlar (dropout kapalı): `fit`, `score` ve `load` hepsi `eval()` bırakır; yoksa
dropout'lu bir ağın (T43) skoru rastgele ve kayıttan yüklenen kopyadan farklı olurdu.

Skor (Büşra'nın kararı, 2026-11-24 — docs/notes/AUTOENCODERS.md):
    score = mean_{son m adım, kanal c} w_c · (x − x̂)²       w_c = 1 / max(E_val[(x − x̂)²]_c, VAR_FLOOR)
- **son m adım** (varsayılan 8): skor pencerenin bitişine (t_end) aittir; t_end'de başlayan bir arıza 128 adımın
  ortalamasında seyrelirdi.
- **kanal ağırlığı**: val-nominal yeniden kurma hatasının kanal başına ortalama karesi; ağın nominalde de iyi
  kuramadığı gürültülü kanal skoru domine etmez. Nominal pencerelerde skorun beklenen değeri ≈ 1.
Eğitim, ağırlıklar ve erken durdurma yalnız nominal koşulardan (ARCHITECTURE §7.2 kural 2). `val` verilmezse eğitim
koşularının bir kısmı **koşu düzeyinde** ayrılır.

torch `ml` ek paketinden (`uv sync --extra ml`); bu modül içe aktarılınca yüklenir.
"""

from __future__ import annotations

import json
from dataclasses import asdict, dataclass, field
from pathlib import Path

import numpy as np
import torch

from satood.data import WindowDataset
from satood.models.base import Detector, check_train_nominal

# Kanal başına yeniden kurma hatası (normalize birim²) tabanı: nominalde sabit bir kanalı (ör. `fsw.mode`) ağ
# neredeyse tam kurar; taban olmasa en ufak değişim skoru tek başına tavana iterdi (OC-SVM'deki FEATURE_SD_FLOOR gibi).
VAR_FLOOR = 1e-2


@dataclass
class AEConfig:
    score_last: int = 8          # skorun alındığı son adım sayısı (m)
    lr: float = 1e-3
    batch_size: int = 256
    max_epochs: int = 30
    patience: int = 5            # val kaybı bu kadar dönem iyileşmezse dur
    max_train: int = 20000       # eğitim penceresi alt örneği (tohumlu)
    max_val: int = 5000
    val_fraction: float = 0.2    # val verilmezse ayrılan eğitim koşusu oranı
    seed: int = 0
    device: str = "cpu"          # "mps" isteğe bağlı; deterministik değil
    model: dict = field(default_factory=dict)  # ağa özgü (alt sınıf doldurur)


class AutoencoderDetector(Detector):
    """Ağdan bağımsız eğitim / skor / kayıt. Alt sınıf `build` ve `name` verir."""

    name = "autoencoder"

    def __init__(self, config: AEConfig | None = None, **overrides):
        self.config = config or AEConfig()
        for k, v in overrides.items():
            if not hasattr(self.config, k):
                raise TypeError(f"bilinmeyen ayar: {k}")
            setattr(self.config, k, v)
        _check_score_last(self.config.score_last)
        self.net: torch.nn.Module | None = None
        self.weights: np.ndarray | None = None  # [C] kanal ağırlıkları
        self.history: list[dict] = []
        self.meta: dict = {}

    # --- alt sınıf ---------------------------------------------------------------------------------------------
    def build(self, n_channels: int, window: int) -> torch.nn.Module:
        raise NotImplementedError

    def loss_last(self) -> int | None:
        """Eğitim ve erken durdurma kaybının kapsadığı son adım sayısı; None = bütün pencere (varsayılan).
        Yalnız son adımları tahmin eden bir ağ (T43 maskeli varyant) burada o adım sayısını verir."""
        return None

    # --- eğitim --------------------------------------------------------------------------------------------------
    def fit(self, train: WindowDataset, val: WindowDataset | None = None) -> AutoencoderDetector:
        cfg = self.config
        _check_score_last(cfg.score_last, train.L)
        check_train_nominal(train)
        if val is not None:
            check_train_nominal(val)
            train_idx, val_ds, val_idx = np.arange(len(train)), val, np.arange(len(val))
            val_runs = [r.run_id for r in val.runs]
        else:
            train_idx, val_idx, val_runs = self._split_runs(train)
            val_ds = train
        rng = np.random.default_rng(cfg.seed)
        train_idx = _subsample(train_idx, cfg.max_train, rng)
        val_idx = _subsample(val_idx, cfg.max_val, rng)
        if len(train_idx) == 0 or len(val_idx) == 0:
            raise ValueError("eğitim ve doğrulama için pencere gerekli")

        torch.manual_seed(cfg.seed)
        torch.use_deterministic_algorithms(cfg.device == "cpu")
        dev = torch.device(cfg.device)
        self.net = self.build(len(train.channels), train.L).to(dev)
        opt = torch.optim.Adam(self.net.parameters(), lr=cfg.lr)
        best, best_state, stale = np.inf, None, 0
        self.history = []
        for epoch in range(cfg.max_epochs):
            self.net.train()
            order = np.random.default_rng(cfg.seed + 1 + epoch).permutation(train_idx)
            total = 0.0
            for b in range(0, len(order), cfg.batch_size):
                x = _batch(train, order[b : b + cfg.batch_size], dev)
                loss = torch.mean(_tail(self.net(x) - x, self.loss_last()) ** 2)
                opt.zero_grad()
                loss.backward()
                opt.step()
                total += loss.item() * len(x)
            val_loss = float(np.mean(self._channel_mse(val_ds, val_idx, dev, last=self.loss_last())))
            self.history.append({"epoch": epoch, "train": total / len(order), "val": val_loss})
            if val_loss < best - 1e-9:
                best, stale = val_loss, 0
                best_state = {k: v.detach().clone() for k, v in self.net.state_dict().items()}
            else:
                stale += 1
                if stale >= cfg.patience:
                    break
        self.net.load_state_dict(best_state)
        self.net.eval()
        # Kanal ağırlıkları: en iyi ağın val-nominal hatasından, skorun kullandığı son m adımda.
        mse = self._channel_mse(val_ds, val_idx, dev, last=cfg.score_last)
        self.weights = 1.0 / np.maximum(mse, VAR_FLOOR)
        self.meta = {"channels": list(train.channels), "window": train.L,
                     "normalizer_runs_hash": train.normalizer_meta.get("runs_hash"),
                     "train_runs": sorted(r.run_id for r in train.runs if r.run_id not in set(val_runs)),
                     "val_runs": sorted(val_runs), "best_val": best, "epochs": len(self.history)}
        return self

    def _split_runs(self, train: WindowDataset) -> tuple[np.ndarray, np.ndarray, list[str]]:
        """Koşu düzeyinde iç doğrulama ayrımı: aynı koşudan pencere iki tarafa düşmez (§7.2 kural 1)."""
        runs = sorted(r.run_id for r in train.runs)
        if len(runs) < 2:
            raise ValueError("iç doğrulama için en az iki eğitim koşusu gerekli (ya da `val` verin)")
        n_val = max(1, int(round(self.config.val_fraction * len(runs))))
        val_runs = sorted(np.random.default_rng(self.config.seed).choice(runs, n_val, replace=False).tolist())
        val_idx = train.run_indices(val_runs)
        train_idx = np.setdiff1d(np.arange(len(train)), val_idx)
        return train_idx, val_idx, val_runs

    @torch.no_grad()
    def _channel_mse(self, ds: WindowDataset, idx: np.ndarray, dev: torch.device, last: int | None) -> np.ndarray:
        """Kanal başına ortalama karesel yeniden kurma hatası (son `last` adım; None = bütün pencere).
        Değerlendirme modunda ölçer ve ağı bulduğu modda bırakır."""
        was_training = self.net.training
        self.net.eval()
        total, n = None, 0
        for b in range(0, len(idx), self.config.batch_size):
            x = _batch(ds, idx[b : b + self.config.batch_size], dev)
            err = _tail(self.net(x) - x, last) ** 2
            s = err.sum(dim=(0, 1)).cpu().double().numpy()
            total = s if total is None else total + s
            n += err.shape[0] * err.shape[1]
        self.net.train(was_training)
        return total / n

    # --- skor ------------------------------------------------------------------------------------------------------
    @torch.no_grad()
    def score(self, x: np.ndarray) -> np.ndarray:
        if self.net is None or self.weights is None:
            raise RuntimeError("önce fit (ya da load)")
        cfg = self.config
        self.net.eval()  # dropout kapalı: skor deterministik ve kayıttan yüklenen kopyayla aynı
        dev = next(self.net.parameters()).device
        w = torch.as_tensor(self.weights, dtype=torch.float32, device=dev)
        out = []
        for b in range(0, len(x), cfg.batch_size):
            xb = torch.tensor(np.asarray(x[b : b + cfg.batch_size]), dtype=torch.float32, device=dev)  # kopya
            err = ((self.net(xb) - xb) ** 2)[:, -cfg.score_last :, :]
            out.append((err * w).mean(dim=(1, 2)).cpu().double().numpy())
        return np.concatenate(out) if out else np.zeros(0)

    # --- kayıt -----------------------------------------------------------------------------------------------------
    def config_dict(self) -> dict:
        return {"name": self.name, **asdict(self.config)}

    def save(self, path: Path) -> None:
        if self.net is None:
            raise RuntimeError("önce fit")
        # Ağırlıklar CPU'da kaydedilir: MPS/CUDA'da eğitilen bir kayıt o cihazın olmadığı makinede de açılır.
        state = {k: v.detach().cpu() for k, v in self.net.state_dict().items()}
        torch.save({"state_dict": state, "config": self.config_dict(),
                    "weights": self.weights.tolist(), "meta": json.dumps(self.meta),
                    "history": json.dumps(self.history)}, Path(path))

    @classmethod
    def load(cls, path: Path, dataset: WindowDataset | None = None,
             device: str | None = None) -> AutoencoderDetector:
        """Kaydı yükler; `dataset` verilirse kanal listesi, pencere ve normalizasyon kimliği uyuşmalı.

        `device` ağın yükleneceği cihazdır; None = eğitimdeki cihaz (`config.device`). Eğitim kaydı olan
        `config.device` değişmez (ör. MPS'te eğitilmiş bir kaydı Linux'ta açmak için `device="cpu"`)."""
        body = torch.load(Path(path), map_location="cpu", weights_only=True)
        cfg = dict(body["config"])
        saved = cfg.pop("name")
        if saved != cls.name:
            raise ValueError(f"kayıt bir {saved} modeli, {cls.name} değil")
        det = cls(AEConfig(**cfg))
        det.meta = json.loads(body["meta"])
        det.history = json.loads(body["history"])
        det.weights = np.asarray(body["weights"], dtype=np.float64)
        if dataset is not None:
            if list(dataset.channels) != det.meta["channels"] or dataset.L != det.meta["window"]:
                raise ValueError("kayıt farklı kanal listesi / pencere uzunluğu ile eğitilmiş")
            if dataset.normalizer_meta.get("runs_hash") != det.meta["normalizer_runs_hash"]:
                raise ValueError("kayıt farklı normalizasyon istatistikleriyle eğitilmiş")
        det.net = det.build(len(det.meta["channels"]), det.meta["window"])
        det.net.load_state_dict(body["state_dict"])
        det.net.to(device or det.config.device)
        det.net.eval()
        return det


def _tail(x: torch.Tensor, last: int | None) -> torch.Tensor:
    """[B, L, C] → son `last` adım; None = hepsi."""
    return x if last is None else x[:, -last:, :]


def _subsample(idx: np.ndarray, n: int, rng: np.random.Generator) -> np.ndarray:
    return np.sort(rng.choice(idx, n, replace=False)) if len(idx) > n else idx


def _batch(ds: WindowDataset, idx: np.ndarray, dev: torch.device) -> torch.Tensor:
    return torch.from_numpy(np.stack([ds[int(i)].x for i in idx])).to(dev)


def _check_score_last(m, window: int | None = None) -> None:
    """Skor penceresi 1 ≤ m ≤ L olmalı. `x[:, -0:, :]` ve m > L bütün pencereyi döndürür: skor sessizce bütün
    pencereden hesaplanırdı (Furkan'ın #85 notu)."""
    if isinstance(m, bool) or not isinstance(m, (int, np.integer)) or m < 1:
        raise ValueError(f"score_last pozitif bir tam sayı olmalı, verilen: {m!r}")
    if window is not None and m > window:
        raise ValueError(f"score_last ({m}) pencere uzunluğunu ({window}) aşamaz")
