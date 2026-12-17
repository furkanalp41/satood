"""FAR hedefli eşik (ML-07, EVALUATION_PROTOCOL §2; karar ADR-010).

τ, val-nominal koşularda **eşik + kalıcılık filtresinden sonra** oluşan alarm segmenti sayısı bütçeyi aşmayacak biçimde
seçilir: bütçe = ⌊hedef FAR × değerlendirilen süre⌋ (T46 `false_alarm_rate` ile aynı sayım). Ham skor yüzdeliği
kullanılmaz: kalıcılık filtresi dikenli bir skorun aşımlarını siler, yavaş değişen bir skorunkileri silmez; aynı
yüzdelik iki yöntemi farklı gerçek FAR'a ayarlardı.

**Tanım.** S(τ) = τ eşiğinde val-nominal alarm segmenti sayısı.

    τ* = en küçük τ öyle ki her τ' ≥ τ için S(τ') ≤ bütçe

"Her τ' ≥ τ" koşulu gerekli, çünkü S tekdüze değil: eşik düşerken yeni segmentler doğar (S artar) ama komşu segmentler
de birleşir (S azalır); en uçta hep alarm veren bir dedektör koşu başına tek segment üretir ve segment sayısına
bakılırsa "az alarm" verir. Yukarıdan inip ilk ihlalde durmak bu sahte çözümleri dışarıda bırakır.

**Algoritma (kesin).** Maliyet O(N·k + N·log(N/64) + n log n): kayan min/max O(N·k), taban araması her ikiye
katlamada hattı bir kez koşar (O(N)), n açma saniyesi üzerindeki kesin geçiş O(n log n). k = kalıcılık. Her saniye
için m(t) = son k skorun en küçüğü, M(t) = en büyüğü.
- Alarm t'de başlayabilir ⇔ m(t) > τ ("açma saniyesi"); açık bir alarm t'de biter ⇔ M(t) ≤ τ.
- Aynı koşudaki ardışık iki açma saniyesi aynı segmenttedir ⇔ aralarındaki M değerlerinin en küçüğü g > τ.
  Yani S(τ) = açma saniyesi sayısı − birleşik (g > τ) komşu çift sayısı.
- S yalnız m değerlerinde yeni segment kazanır; iki ardışık m değeri arasında τ büyüdükçe yalnız bölünme olur, yani
  aralıktaki en büyük S aralığın üst ucundadır. Her m değeri v için "üst uçtaki" S tek sayımla bulunur:
  açma saniyeleri {m ≥ v}, birleşik çiftler {g ≥ v}.
- m değerleri büyükten küçüğe eklenir. Eklenen her saniye bir komşu çifti ikiye böler; çiftlerin yaşam aralıkları
  ekleme sırasını tersten oynatarak (bağlı listeden silerek) bulunur ve birleşik çift sayısı fark dizisiyle toplanır.
- Yalnız bir taban eşiğinin (S'nin bütçeyi aştığı, ikiye katlayarak bulunan bir τ) üstündeki saniyeler işlenir.
"""

from __future__ import annotations

from collections.abc import Sequence
from dataclasses import dataclass

import numpy as np

from satood.scoring.persistence import count_segments, persistence_filter

SECONDS_PER_DAY = 86400.0


@dataclass(frozen=True)
class ThresholdFit:
    tau: float                    # alarm: score > tau
    target_far_per_day: float
    persistence_s: int
    hours: float                  # eşiğin ayarlandığı val-nominal süre
    allowed_segments: int         # bütçe = ⌊hedef × süre⌋
    segments: int                 # τ'da val-nominal alarm segmenti sayısı (≤ bütçe)
    far_per_day: float            # = segments / süre
    resolution_per_day: float     # bu sürede ölçülebilen en küçük sıfırdan farklı FAR (1 segment / süre)
    n_runs: int
    n_candidates: int             # kesin aramada işlenen açma saniyesi sayısı


def nominal_segments(runs: Sequence[np.ndarray], tau: float, k: int) -> int:
    """S(τ): koşular birleştirilmeden, her koşuda eşik + kalıcılık filtresi sonrası alarm segmenti sayısı."""
    return sum(count_segments(persistence_filter(np.asarray(s) > tau, k)) for s in runs)


def _trailing(x: np.ndarray, k: int, fn, fill: float) -> np.ndarray:
    """out[t] = fn(x[t − k + 1 .. t]); ilk k − 1 saniye (eksik pencere) `fill`."""
    out = np.full(len(x), fill)
    if len(x) >= k:
        out[k - 1:] = fn(np.lib.stride_tricks.sliding_window_view(x, k), axis=1)
    return out


def fit_threshold(runs: Sequence[np.ndarray], target_far_per_day: float = 1.0, k: int = 5) -> ThresholdFit:
    """`runs`: val-nominal koşuların 1 Hz skor dizileri (her biri bir koşu). → τ* ve ayar kaydı."""
    if target_far_per_day <= 0:
        raise ValueError("hedef FAR pozitif olmalı")
    if k < 1:
        raise ValueError("kalıcılık k ≥ 1 olmalı")
    runs = [np.asarray(s, dtype=np.float64) for s in runs]
    n_total = sum(len(s) for s in runs)
    if n_total == 0:
        raise ValueError("eşik için val-nominal skor gerekli")
    if not all(np.isfinite(s).all() for s in runs):
        raise ValueError("skorlar sonlu olmalı (NaN / inf var)")
    hours = n_total / 3600.0
    allowed = int(np.floor(target_far_per_day * n_total / SECONDS_PER_DAY + 1e-9))

    m = np.concatenate([_trailing(s, k, np.min, -np.inf) for s in runs])
    big = np.concatenate([_trailing(s, k, np.max, np.inf) for s in runs])
    run_of = np.concatenate([np.full(len(s), r) for r, s in enumerate(runs)])
    m_desc = np.sort(m[np.isfinite(m)])[::-1]
    if len(m_desc) == 0:
        raise ValueError(f"hiçbir koşu kalıcılık süresi ({k} s) kadar uzun değil")

    # Taban: S'nin bütçeyi aştığı bir eşik; yalnız onun üstündeki saniyeler işlenir. Yukarıdan, açma saniyesi sayısı
    # ikiye katlanarak aranır; bulunamazsa (kısa ya da çok düzgün veri) bütün saniyeler işlenir.
    floor = -np.inf
    n_on = max(64, 4 * (allowed + 1))
    while n_on < len(m_desc):
        candidate = float(m_desc[n_on - 1])
        if nominal_segments(runs, candidate, k) > allowed:
            floor = candidate
            break
        n_on *= 2

    pos = np.flatnonzero(m > floor)                # açma saniyeleri (taban üstü), zaman sırasında
    n = len(pos)
    mv = m[pos]
    # gap[j] = pos[j-1] ile pos[j] arasındaki (pos[j-1], pos[j]] M değerlerinin en küçüğü; koşu sınırında −inf (ayrı)
    gap = np.full(n, -np.inf)
    if n > 1:
        padded = np.append(big, np.inf)            # reduceat son indeksin dizide olmasını ister
        between = np.minimum.reduceat(padded, np.append(pos[:-1] + 1, pos[-1] + 1))[:-1]
        same_run = run_of[pos[1:]] == run_of[pos[:-1]]
        gap[1:] = np.where(same_run, between, -np.inf)

    values = np.unique(mv)[::-1]                   # v_0 > v_1 > ... : aday eşikler
    q = len(values)
    step = (q - 1) - np.searchsorted(values[::-1], mv)   # her saniyenin eklendiği adım (büyük m önce)
    inserted = np.cumsum(np.bincount(step, minlength=q))  # adım j sonunda açma saniyesi sayısı

    # Ekleme sırasını tersten oynat: en küçük m'den başlayarak bağlı listeden sil. e silinirken (p, e) ve (e, s)
    # çiftleri "e'nin eklendiği adımda doğmuş" olarak kaydedilir; (p, s) çifti o adımda ölmüş olur.
    prev = np.arange(-1, n - 1)
    nxt = np.arange(1, n + 1)
    nxt[-1] = -1
    dies = np.full(n, q)                           # (prev[j], j) çiftinin öldüğü adım; q = hiç ölmedi
    pairs: list[tuple[float, int, int]] = []       # (gap, doğduğu adım, öldüğü adım)
    prev_l, nxt_l, dies_l, gap_l, step_l = prev.tolist(), nxt.tolist(), dies.tolist(), gap.tolist(), step.tolist()
    for e in np.argsort(mv, kind="stable").tolist():
        p, s, born = prev_l[e], nxt_l[e], step_l[e]
        if p >= 0:
            pairs.append((gap_l[e], born, dies_l[e]))
            nxt_l[p] = s
        if s >= 0:
            pairs.append((gap_l[s], born, dies_l[s]))
            prev_l[s] = p
            gap_l[s] = min(gap_l[s], gap_l[e])
            dies_l[s] = born
    pair_gap = np.array([g for g, _, _ in pairs], dtype=np.float64)
    pair_born = np.array([b for _, b, _ in pairs], dtype=np.int64)
    pair_dies = np.array([d for _, _, d in pairs], dtype=np.int64)
    # Çift, adım j'de birleşiktir ⇔ yaşıyor ve gap ≥ v_j. v azalan olduğu için birleşme adımı tek bir eşiktir.
    joins_at = np.searchsorted(-values, -pair_gap, side="left")
    start = np.maximum(pair_born, joins_at)
    live = start < pair_dies
    diff = np.zeros(q + 1, dtype=np.int64)
    np.add.at(diff, start[live], 1)
    np.add.at(diff, pair_dies[live], -1)
    joined = np.cumsum(diff)[:q]
    worst = inserted - joined                      # [v_{j+1}, v_j) aralığında S'nin en büyük değeri
    over = np.flatnonzero(worst > allowed)
    if len(over) == 0:
        if np.isfinite(floor):  # taban ihlali bir aralıkta görünmeliydi
            raise RuntimeError("eşik araması tutarsız: taban ihlali aday aralıklarında bulunamadı")
        # Sürekli alarm koşu başına tek segmenttir: bütçe koşu sayısına yaklaşınca o bile hedefi tutar.
        raise ValueError(
            f"hedef FAR ({target_far_per_day:g}/gün) her eşikte sağlanıyor (bütçe {allowed} segment, {len(runs)} koşu, "
            f"{hours:.2f} saat): sürekli alarm bile hedefi tuttuğu için segment sayısı bir eşik belirlemiyor. Hedef, "
            f"koşu başına bir segmentten sıkı olmalı.")
    tau = float(values[over[0]])

    segments = nominal_segments(runs, tau, k)
    if segments > allowed:
        raise RuntimeError(f"eşik araması tutarsız: τ = {tau} için {segments} segment > bütçe {allowed}")
    return ThresholdFit(tau=tau, target_far_per_day=float(target_far_per_day), persistence_s=int(k), hours=hours,
                        allowed_segments=allowed, segments=segments, far_per_day=segments / hours * 24.0,
                        resolution_per_day=24.0 / hours, n_runs=len(runs), n_candidates=n)
