"""Ortak dedektör arayüzü (T41; T42–T44 de uyar — ARCHITECTURE §7.3).

Bir dedektör sonu-hizalı pencereleri (T40) skorlar; büyük skor = daha anormal. Skor pencerenin `t_end` anına aittir
ve eşik/kalıcılık (T45), metrikler (T46) bu skor serisini kullanır.
"""

from __future__ import annotations

from abc import ABC, abstractmethod
from collections.abc import Callable
from typing import NamedTuple

import numpy as np
import pandas as pd

from satood.data import WindowDataset
from satood.data.windows import check_disjoint

DEFAULT_BATCH = 4096


class Detector(ABC):
    """`fit(train)` → `score(x[N, L, C]) → [N]`; `score_run` bir koşuyu parti parti skorlar."""

    name: str = "detector"
    supervised: bool = False

    @abstractmethod
    def fit(self, train: WindowDataset) -> Detector: ...

    @abstractmethod
    def score(self, x: np.ndarray) -> np.ndarray: ...

    def score_run(self, ds: WindowDataset, run_id: str, batch: int = DEFAULT_BATCH) -> pd.DataFrame:
        """Stride-1 görünümü (T40 `iter_run`) parti parti skorlar → `t_end`, `score`, etiketler. Bellek: tek parti."""
        view, meta = ds.iter_run(run_id)
        scores = np.concatenate([self.score(np.asarray(view[i : i + batch])) for i in range(0, len(view), batch)]
                                ) if len(view) else np.zeros(0)
        out = meta.copy()
        out.insert(1, "score", scores.astype(np.float64))
        out.insert(0, "run_id", run_id)
        return out


def check_train_nominal(train: WindowDataset) -> None:
    """Koşu düzeyinde denetim: arıza satırı içeren koşu varsa hata. Pencere-bitiş etiketleri yetmez — stride > 1'de iki
    bitiş arasına düşen arıza satırları gözden kaçar, ama pencerelerin içine (ve LimitCheck sınırlarına) girer."""
    if len(train) == 0:
        raise ValueError("eğitim kümesi boş")
    bad = [run.run_id for run in train.runs if run.active.any()]
    if bad:
        raise ValueError(f"denetimsiz dedektör arızalı koşuyla eğitilemez (yalnız train-nominal): {bad[:5]}")


def nominal_training_indices(train: WindowDataset, max_windows: int | None = None, seed: int = 0) -> np.ndarray:
    """Denetimsiz eğitim pencerelerinin indeksleri (kopyasız). `max_windows` verilirse tohumlu alt örnek."""
    check_train_nominal(train)
    idx = np.arange(len(train))
    if max_windows is not None and len(idx) > max_windows:
        idx = np.sort(np.random.default_rng(seed).choice(len(idx), max_windows, replace=False))
    return idx


def family_codes(families) -> set[int]:
    """Aile adları ya da kodları → kod kümesi (`FAULT_FAMILIES`)."""
    from satood.schema_gen import FAULT_FAMILIES

    out = set()
    for f in families or ():
        if isinstance(f, str):
            if f not in FAULT_FAMILIES:
                raise ValueError(f"bilinmeyen arıza ailesi: {f}")
            out.add(FAULT_FAMILIES[f])
        elif int(f) in FAULT_FAMILIES.values():
            out.add(int(f))
        else:  # bilinmeyen kod sessizce geçseydi kural 3 hiçbir şeyi yasaklamadan "denetlenmiş" görünürdü
            raise ValueError(f"bilinmeyen arıza ailesi kodu: {f}")
    return out


def check_no_families(ds: WindowDataset, families) -> None:
    """§7.2 kural 3, koşu düzeyinde: OOD test ailesi denetimli eğitim/val koşularının hiçbir satırında bulunamaz."""
    codes = family_codes(families)
    if not codes:
        return
    bad = [run.run_id for run in ds.runs if np.isin(run.family, list(codes)).any()]
    if bad:
        raise ValueError(f"yasak (OOD test) arıza ailesi eğitim/val koşusunda — §7.2 kural 3: {bad[:5]}")


def run_family(run) -> int:
    """Koşunun baskın arıza ailesi (en çok satırı olan; nominal koşu 0) — tabakalı bölme için."""
    fam = run.family[run.family > 0]
    return int(np.bincount(fam).argmax()) if len(fam) else 0


def stratified_run_split(ds: WindowDataset, fraction: float, seed: int) -> tuple[list[str], list[str]]:
    """Koşu düzeyinde, aileye göre tabakalı iç doğrulama ayrımı → (train_runs, val_runs).

    Her grupta round(fraction·n) koşu (en az 1, grupta ≥ 2 koşu varsa) val'e; tek koşulu grup eğitimde kalır."""
    groups: dict[int, list[str]] = {}
    for run in ds.runs:
        groups.setdefault(run_family(run), []).append(run.run_id)
    rng = np.random.default_rng(seed)
    val: list[str] = []
    for fam in sorted(groups):
        runs = sorted(groups[fam])
        if len(runs) < 2:
            continue
        n_val = min(len(runs) - 1, max(1, int(round(fraction * len(runs)))))
        val += rng.choice(runs, n_val, replace=False).tolist()
    if not val:
        raise ValueError("iç doğrulama için her grupta en az iki koşu gerekli (ya da `val` verin)")
    val = sorted(val)
    return sorted(r.run_id for r in ds.runs if r.run_id not in set(val)), val


def labelled_indices(ds: WindowDataset, run_ids: list[str] | None = None, max_windows: int | None = None,
                     seed: int = 0) -> tuple[np.ndarray, np.ndarray]:
    """Denetimli eğitim/val pencereleri → (indeks, aile etiketi). "Kuyruk" pencereleri (t_end nominal ama pencerede
    arızalı satır var) çıkarılır (T44 karar 2). `run_ids` verilirse yalnız o koşular; `max_windows`: tohumlu
    alt örnek."""
    family, n_active = ds.window_targets()
    keep = ~((family == 0) & (n_active > 0))
    if run_ids is not None:
        keep &= np.isin(np.arange(len(ds)), ds.run_indices(run_ids))
    idx = np.flatnonzero(keep)
    if max_windows is not None and len(idx) > max_windows:
        idx = np.sort(np.random.default_rng(seed).choice(idx, max_windows, replace=False))
    return idx, family[idx].astype(np.int64)


CLASS_WEIGHTING = ("balanced", "sqrt", "none")


def balanced_class_weights(y: np.ndarray, classes: np.ndarray, clip: tuple[float, float] = (0.1, 10.0),
                           mode: str = "balanced") -> np.ndarray:
    """Sınıf ağırlıkları (T44 karar 3), kırpılmış. `balanced`: w_k = n / (K · n_k) — her sınıf kayba toplamda eşit
    katkı verir (varsayılan); `sqrt`: bunun karekökü (yumuşak); `none`: hepsi 1. Mod T47'de aranabilir."""
    if mode not in CLASS_WEIGHTING:
        raise ValueError(f"bilinmeyen sınıf ağırlığı modu: {mode} ({CLASS_WEIGHTING})")
    counts = np.array([(y == c).sum() for c in classes], dtype=np.float64)
    if (counts == 0).any():
        raise ValueError(f"eğitimde örneği olmayan sınıf: {classes[counts == 0].tolist()}")
    w = len(y) / (len(classes) * counts)
    w = {"balanced": w, "sqrt": np.sqrt(w), "none": np.ones_like(w)}[mode]
    return np.clip(w, *clip)


def check_dataset_identity(meta: dict, dataset: WindowDataset | None) -> None:
    """Kayıt farklı kanal listesi / pencere / normalizasyonla yüklenmesin (T42 ile aynı denetim)."""
    if dataset is None:
        return
    if list(dataset.channels) != meta["channels"] or dataset.L != meta["window"]:
        raise ValueError("kayıt farklı kanal listesi / pencere uzunluğu ile eğitilmiş")
    if dataset.normalizer_meta.get("runs_hash") != meta["normalizer_runs_hash"]:
        raise ValueError("kayıt farklı normalizasyon istatistikleriyle eğitilmiş")


def log_odds_fault(logits: np.ndarray) -> np.ndarray:
    """Sınıf logitleri [N, K] (sütun 0 = nominal) → log(1 − p₀) − log p₀ = logsumexp(z₁..) − z₀ (T44 karar 4).

    `1 − p(nominal)` ile monoton (aynı AUROC / eşik) ama p₀ → 1'de float'ta doymaz."""
    z = np.asarray(logits, dtype=np.float64)
    zf = z[:, 1:]
    m = zf.max(axis=1, keepdims=True)
    return (m[:, 0] + np.log(np.exp(zf - m).sum(axis=1))) - z[:, 0]


def nominal_training_windows(train: WindowDataset, max_windows: int | None = None,
                             seed: int = 0) -> np.ndarray:
    """Denetimsiz eğitim kümesi [n, L, C] (kopya): arızalı koşu varsa hata (yalnız train-nominal).

    Yalnız seçilen pencereler kopyalanır (tam veri kümesinde bütün pencereleri kopyalamak ~55 GB olurdu —
    DATA_PIPELINE.md). Öznitelik tabanlı dedektörler `nominal_training_features` ile parti parti çalışır.
    """
    return np.stack([train[int(i)].x for i in nominal_training_indices(train, max_windows, seed)])


def nominal_training_features(train: WindowDataset, featurize: Callable[[np.ndarray], np.ndarray],
                              max_windows: int | None = None, seed: int = 0,
                              batch: int = DEFAULT_BATCH) -> np.ndarray:
    """`featurize(x[b, L, C])` parti parti: tepe bellek tek parti pencere + öznitelik matrisi (pencere yığını yok)."""
    idx = nominal_training_indices(train, max_windows, seed)
    return np.concatenate([featurize(np.stack([train[int(i)].x for i in idx[k : k + batch]]))
                           for k in range(0, len(idx), batch)])


class SupervisedSplit(NamedTuple):
    """Denetimli eğitimin girdileri: pencere indeksleri, sınıf indeksleri (0..K-1), sınıf → aile kodu."""

    train_idx: np.ndarray
    y_train: np.ndarray       # sınıf indeksi
    val_ds: WindowDataset
    val_idx: np.ndarray
    y_val: np.ndarray
    classes: np.ndarray       # [K] aile kodu; classes[0] = 0 (nominal)
    train_runs: list[str]
    val_runs: list[str]


def supervised_split(train: WindowDataset, val: WindowDataset | None, forbidden, val_fraction: float,
                     max_train: int | None, max_val: int | None, seed: int) -> SupervisedSplit:
    """Ortak hazırlık (1D-CNN, LSTM, GBDT): kural 3 denetimi, koşu düzeyinde tabakalı val, kuyruk ayıklama, sınıflar."""
    check_no_families(train, forbidden)
    if val is not None:
        check_no_families(val, forbidden)
        train_runs, val_runs, val_ds = sorted(r.run_id for r in train.runs), sorted(r.run_id for r in val.runs), val
        check_disjoint(train=train_runs, val=val_runs)
    else:
        train_runs, val_runs = stratified_run_split(train, val_fraction, seed)
        val_ds = train
    tr_idx, tr_fam = labelled_indices(train, train_runs, max_train, seed)
    va_idx, va_fam = labelled_indices(val_ds, val_runs, max_val, seed + 1)
    classes = np.unique(np.concatenate([[0], tr_fam])).astype(np.int64)
    if len(classes) < 2:
        raise ValueError("denetimli eğitim için en az bir arıza ailesi gerekli")
    if not (tr_fam == 0).any():
        raise ValueError("eğitimde nominal pencere yok")
    unseen = sorted(set(va_fam.tolist()) - set(classes.tolist()))
    if unseen:
        raise ValueError(f"val'de eğitimde görülmemiş aile var: {unseen} (görülen aileler eğitimde olmalı)")
    if len(tr_idx) == 0 or len(va_idx) == 0:
        raise ValueError("eğitim ve doğrulama için pencere gerekli")
    if not (va_fam > 0).any():
        # Otokodlayıcıda val nominal olmak zorunda, burada ID arıza içermek zorunda (aynı imza, zıt gereksinim):
        # yalnız nominal val'de erken durdurma ve sınıf kaybı teşhisi ölçmez (#87 incelemesi).
        raise ValueError("doğrulama kümesinde arıza penceresi yok — denetimli val görülen arıza ailelerini içermeli")
    return SupervisedSplit(tr_idx, np.searchsorted(classes, tr_fam), val_ds, va_idx, np.searchsorted(classes, va_fam),
                           classes, train_runs, val_runs)
