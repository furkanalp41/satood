"""Denetimli sınıflandırıcı dedektörler (T44, ML-06): 1D-CNN ve LSTM; GBDT torch'suz ayrı modülde (gbdt.py).

Nominal + **görülen** arıza aileleriyle eğitilir; pencere etiketi `fault_family(t_end)` (0 = nominal). Bir dedektör iki
şey verir (ARCHITECTURE §7.3):
- **tespit skoru**  `log(1 − p₀) − log p₀ = logsumexp(z_arıza) − z₀` — `1 − p(nominal)` ile monoton (aynı AUROC ve FAR
  eşiği) ama float'ta iki uçta da doymaz (karar 4; yumuşatma bu uzayda);
- **teşhis**        `diagnose(x)` → arıza sınıfları arasında argmax'ın aile kodu (yalnız ID raporlanır; OOD'de tanım
  gereği yanlıştır).
Sınıf dengesizliği ağırlıklı çapraz entropiyle (`w_k = n / (K·n_k)`, kırpılmış); "kuyruk" pencereleri eğitimden
çıkarılır; OOD test aileleri eğitim/val'e giremez (`forbidden_families`, §7.2 kural 3). Kararlar:
planning/prompts/T44.md, docs/notes/SUPERVISED.md.

torch `ml` ek paketinden; bu modül içe aktarılınca yüklenir.
"""

from __future__ import annotations

import copy
import json
from dataclasses import asdict, dataclass, field
from pathlib import Path

import numpy as np
import torch
from torch import nn
from torch.nn import functional as F

from satood.data import WindowDataset
from satood.models.autoencoder import _batch
from satood.models.base import (
    Detector,
    balanced_class_weights,
    check_dataset_identity,
    family_codes,
    log_odds_fault,
    supervised_split,
)


@dataclass
class ClfConfig:
    lr: float = 1e-3
    batch_size: int = 256
    max_epochs: int = 30
    patience: int = 5            # val kaybı bu kadar dönem iyileşmezse dur
    max_train: int = 40000       # eğitim penceresi alt örneği (tohumlu)
    max_val: int = 10000
    val_fraction: float = 0.2    # val verilmezse aileye göre tabakalı ayrılan koşu oranı
    class_weighting: str = "balanced"   # "balanced" | "sqrt" | "none" (karar 3)
    weight_clip: tuple[float, float] = (0.1, 10.0)
    weight_decay: float = 0.0    # AdamW ağırlık sönümü; ezberlemeye karşı T47'de aranır
    seed: int = 0
    device: str = "cpu"          # "mps" isteğe bağlı; deterministik değil
    model: dict = field(default_factory=dict)


class ClassifierDetector(Detector):
    """Ağdan bağımsız eğitim / skor / teşhis / kayıt. Alt sınıf `build(C, L, K)` (logit [B, K]) ve `name` verir."""

    name = "classifier"
    supervised = True
    default_model: dict = {}

    def __init__(self, config: ClfConfig | None = None, **overrides):
        model = overrides.pop("model", {})
        # kopya: iki dedektör aynı ClfConfig nesnesiyle kurulursa birinin ayarı ötekini değiştirmesin
        self.config = copy.deepcopy(config) if config is not None else ClfConfig()
        for k, v in overrides.items():
            if not hasattr(self.config, k):
                raise TypeError(f"bilinmeyen ayar: {k}")
            setattr(self.config, k, v)
        self.config.weight_clip = tuple(self.config.weight_clip)
        self.config.model = {**self.default_model, **self.config.model, **model}
        self.net: nn.Module | None = None
        self.classes: np.ndarray | None = None
        self.class_weights: np.ndarray | None = None
        self.history: list[dict] = []
        self.meta: dict = {}

    def build(self, n_channels: int, window: int, n_classes: int) -> nn.Module:
        raise NotImplementedError

    # --- eğitim --------------------------------------------------------------------------------------------------
    def fit(self, train: WindowDataset, val: WindowDataset | None = None,
            forbidden_families=()) -> ClassifierDetector:
        cfg = self.config
        if cfg.max_epochs < 1:
            raise ValueError(f"max_epochs en az 1 olmalı, verilen: {cfg.max_epochs}")
        sp = supervised_split(train, val, forbidden_families, cfg.val_fraction, cfg.max_train, cfg.max_val, cfg.seed)
        self.classes = sp.classes
        self.class_weights = balanced_class_weights(sp.y_train, np.arange(len(sp.classes)), cfg.weight_clip,
                                                    cfg.class_weighting)

        torch.manual_seed(cfg.seed)
        torch.use_deterministic_algorithms(cfg.device == "cpu")
        dev = torch.device(cfg.device)
        w = torch.as_tensor(self.class_weights, dtype=torch.float32, device=dev)
        self.net = self.build(len(train.channels), train.L, len(sp.classes)).to(dev)
        opt = torch.optim.AdamW(self.net.parameters(), lr=cfg.lr, weight_decay=cfg.weight_decay)
        y_train = torch.as_tensor(sp.y_train, device=dev)
        best, best_state, stale = np.inf, None, 0
        self.history = []
        for epoch in range(cfg.max_epochs):
            self.net.train()
            order = np.random.default_rng(cfg.seed + 1 + epoch).permutation(len(sp.train_idx))
            total = 0.0
            for b in range(0, len(order), cfg.batch_size):
                sel = order[b : b + cfg.batch_size]
                loss = F.cross_entropy(self.net(_batch(train, sp.train_idx[sel], dev)), y_train[sel], weight=w)
                opt.zero_grad()
                loss.backward()
                opt.step()
                total += loss.item() * len(sel)
            val_loss = self._val_loss(sp.val_ds, sp.val_idx, sp.y_val, w, dev)
            self.history.append({"epoch": epoch, "train": total / len(order), "val": val_loss})
            if val_loss < best - 1e-9:
                best, stale = val_loss, 0
                best_state = {k: v.detach().clone() for k, v in self.net.state_dict().items()}
            else:
                stale += 1
                if stale >= cfg.patience:
                    break
        if best_state is None:  # her dönemde val kaybı NaN (ıraksama): en iyi dönem yok
            raise RuntimeError(f"hiçbir dönemde sonlu doğrulama kaybı yok: {[h['val'] for h in self.history]}")
        self.net.load_state_dict(best_state)  # son dönem değil, en iyi dönem
        self.net.eval()
        self.meta = {"channels": list(train.channels), "window": train.L,
                     "normalizer_runs_hash": train.normalizer_meta.get("runs_hash"),
                     "train_runs": sp.train_runs, "val_runs": sp.val_runs,
                     "seen_families": [int(c) for c in sp.classes[1:]],
                     "forbidden_families": sorted(family_codes(forbidden_families)),
                     "n_train": int(len(sp.train_idx)), "best_val": best, "epochs": len(self.history)}
        return self

    @torch.no_grad()
    def _val_loss(self, ds, idx, y, w, dev) -> float:
        """Ağırlıklı çapraz entropi (eğitimdekiyle aynı tanım: Σ w_y·ℓ / Σ w_y)."""
        self.net.eval()
        num = den = 0.0
        for b in range(0, len(idx), self.config.batch_size):
            yb = torch.as_tensor(y[b : b + self.config.batch_size], device=dev)
            logits = self.net(_batch(ds, idx[b : b + self.config.batch_size], dev))
            num += F.cross_entropy(logits, yb, weight=w, reduction="sum").item()
            den += w[yb].sum().item()
        return num / den

    # --- çıkarım ---------------------------------------------------------------------------------------------------
    @torch.no_grad()
    def logits(self, x: np.ndarray) -> np.ndarray:
        if self.net is None:
            raise RuntimeError("önce fit (ya da load)")
        self.net.eval()  # dropout kapalı: çağıran ağı eğitim modunda bıraksa da skor deterministik
        dev = next(self.net.parameters()).device
        out = []
        for b in range(0, len(x), self.config.batch_size):
            xb = torch.tensor(np.asarray(x[b : b + self.config.batch_size]), dtype=torch.float32, device=dev)
            out.append(self.net(xb).cpu().double().numpy())
        return np.concatenate(out) if out else np.zeros((0, len(self.classes)))

    def score(self, x: np.ndarray) -> np.ndarray:
        return log_odds_fault(self.logits(x))

    def predict_proba(self, x: np.ndarray) -> np.ndarray:
        z = self.logits(x)
        z = np.exp(z - z.max(axis=1, keepdims=True))
        return z / z.sum(axis=1, keepdims=True)

    def diagnose(self, x: np.ndarray) -> np.ndarray:
        """Aile kodu: arıza sınıfları arasında argmax (nominal yarışmaz — "alarm verildiyse hangi aile?")."""
        return self.classes[1 + self.logits(x)[:, 1:].argmax(axis=1)]

    # --- kayıt -----------------------------------------------------------------------------------------------------
    def config_dict(self) -> dict:
        return {"name": self.name, **asdict(self.config)}

    def save(self, path: Path) -> None:
        if self.net is None:
            raise RuntimeError("önce fit")
        # Ağırlıklar CPU'da kaydedilir: MPS/CUDA'da eğitilen bir kayıt o cihazın olmadığı makinede de açılır (#82).
        state = {k: v.detach().cpu() for k, v in self.net.state_dict().items()}
        torch.save({"state_dict": state, "config": json.dumps(self.config_dict()),
                    "classes": self.classes.tolist(), "class_weights": self.class_weights.tolist(),
                    "meta": json.dumps(self.meta), "history": json.dumps(self.history)}, Path(path))

    @classmethod
    def load(cls, path: Path, dataset: WindowDataset | None = None,
             device: str | None = None) -> ClassifierDetector:
        """Kaydı yükler (AutoencoderDetector.load ile aynı sözleşme). `dataset` verilirse kanal listesi, pencere ve
        normalizasyon kimliği uyuşmalı. `device`: ağın yükleneceği cihaz; None = eğitimdeki (`config.device`),
        o değişmez (ör. MPS'te eğitilmiş kaydı Linux'ta açmak için `device="cpu"`)."""
        body = torch.load(Path(path), map_location="cpu", weights_only=True)
        cfg = json.loads(body["config"])
        saved = cfg.pop("name")
        if saved != cls.name:
            raise ValueError(f"kayıt bir {saved} modeli, {cls.name} değil")
        det = cls(ClfConfig(**cfg))
        det.meta = json.loads(body["meta"])
        det.history = json.loads(body["history"])
        det.classes = np.asarray(body["classes"], dtype=np.int64)
        det.class_weights = np.asarray(body["class_weights"], dtype=np.float64)
        check_dataset_identity(det.meta, dataset)
        det.net = det.build(len(det.meta["channels"]), det.meta["window"], len(det.classes))
        det.net.load_state_dict(body["state_dict"])
        det.net.to(device or det.config.device)
        det.net.eval()
        return det


# --- ağlar ---------------------------------------------------------------------------------------------------------
class _CausalConv(nn.Module):
    """Yalnız geçmişe bakan 1D konvolüsyon: solda (k−1)·d dolgu; çıktı t yalnız ≤ t girdilere bağlı."""

    def __init__(self, c_in: int, c_out: int, kernel: int, dilation: int):
        super().__init__()
        self.pad = (kernel - 1) * dilation
        self.conv = nn.Conv1d(c_in, c_out, kernel, dilation=dilation)

    def forward(self, x: torch.Tensor) -> torch.Tensor:  # [B, C, L]
        return self.conv(F.pad(x, (self.pad, 0)))


class _CNN1DNet(nn.Module):
    def __init__(self, n_channels: int, n_classes: int, width: int, kernel: int, dilations: list[int],
                 dropout: float):
        super().__init__()
        layers, c = [], n_channels
        for d in dilations:
            layers += [_CausalConv(c, width, kernel, d), nn.ReLU()]
            c = width
        self.body = nn.Sequential(*layers)
        self.head = nn.Sequential(nn.Dropout(dropout), nn.Linear(2 * width, n_classes))

    def forward(self, x: torch.Tensor) -> torch.Tensor:  # [B, L, C] → [B, K]
        h = self.body(x.transpose(1, 2))                      # [B, W, L]
        return self.head(torch.cat([h.mean(dim=2), h[:, :, -1]], dim=1))


class _LSTMNet(nn.Module):
    def __init__(self, n_channels: int, n_classes: int, hidden: int, layers: int, dropout: float):
        super().__init__()
        self.lstm = nn.LSTM(n_channels, hidden, num_layers=layers, batch_first=True)
        self.head = nn.Sequential(nn.Dropout(dropout), nn.Linear(hidden, n_classes))

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        _, (h, _) = self.lstm(x)
        return self.head(h[-1])


class CNN1DClassifier(ClassifierDetector):
    """Nedensel genişleyen 1D-CNN; havuz = [zaman ortalaması ‖ son adım] (son adım t_end'de başlayan arızayı
    seyreltmez). Alıcı alan 1 + (k−1)·Σd = 29 adım (k = 5, d = 1/2/4)."""

    name = "cnn1d"
    default_model = {"width": 64, "kernel": 5, "dilations": [1, 2, 4], "dropout": 0.0}

    def build(self, n_channels: int, window: int, n_classes: int) -> nn.Module:  # noqa: ARG002
        m = self.config.model
        return _CNN1DNet(n_channels, n_classes, m["width"], m["kernel"], list(m["dilations"]), m["dropout"])


class LSTMClassifier(ClassifierDetector):
    """LSTM (C → H) → son gizli durum → doğrusal → K."""

    name = "lstm_clf"
    default_model = {"hidden": 64, "layers": 1, "dropout": 0.0}

    def build(self, n_channels: int, window: int, n_classes: int) -> nn.Module:  # noqa: ARG002
        m = self.config.model
        return _LSTMNet(n_channels, n_classes, m["hidden"], m["layers"], m["dropout"])
