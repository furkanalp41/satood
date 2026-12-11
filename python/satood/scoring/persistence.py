"""Kalıcılık filtresi ve skor yumuşatma (EVALUATION_PROTOCOL §2). Hepsi nedensel: t anındaki çıktı yalnız ≤ t girdisine
bağlıdır; aksi tespit gecikmesini yapay olarak küçültürdü (§1).
"""

from __future__ import annotations

import numpy as np


def persistence_filter(above: np.ndarray, k: int) -> np.ndarray:
    """`k` ardışık saniye eşik üstü → alarm başlar; `k` ardışık saniye eşik altı → biter.

    Alarm, k. ardışık eşik-üstü saniyede 1 olur (geriye doğru doldurulmaz: operatör alarmı o an görür) ve k. ardışık
    eşik-altı saniyede 0 olur. Arada kalan kısa kesintiler alarmı bölmez. `k = 1` filtreyi kapatır (alarm = above).

    Durum makinesi: açıksa `k` ardışık alt, kapalıysa `k` ardışık üst bekler. Vektörel karşılığı: her saniyede "o an
    biten ardışık blok ≥ k mı" olayına bakılır; alarm, son olayın türüdür (üst bloğu → 1, alt bloğu → 0).
    """
    if k < 1:
        raise ValueError("kalıcılık k ≥ 1 olmalı")
    a = np.asarray(above, dtype=bool)
    n = len(a)
    if n == 0:
        return np.zeros(0, dtype=bool)
    # run[t] = t'de biten, a[t] ile aynı değerdeki ardışık bloğun uzunluğu
    idx = np.arange(n)
    change = np.concatenate(([True], a[1:] != a[:-1]))
    run = idx - np.maximum.accumulate(np.where(change, idx, 0)) + 1
    event = run >= k  # bu saniyede durum a[t]'ye kesinleşir
    last = np.maximum.accumulate(np.where(event, idx, -1))  # ≤ t olan son olayın indeksi (-1: henüz yok)
    return np.where(last >= 0, a[np.maximum(last, 0)], False)


def count_segments(alarm: np.ndarray) -> int:
    """Alarm segmenti (ardışık 1 bloğu) sayısı."""
    a = np.asarray(alarm, dtype=bool)
    return int(a[0]) + int(np.sum(a[1:] & ~a[:-1])) if len(a) else 0


def smooth_scores(score: np.ndarray, w: int) -> np.ndarray:
    """Nedensel kayan ortalama: son `w` skorun ortalaması (ilk w − 1 saniyede eldeki kadarının). `w = 1` → değişmez."""
    if w < 1:
        raise ValueError("yumuşatma penceresi w ≥ 1 olmalı")
    s = np.asarray(score, dtype=np.float64)
    if w == 1 or len(s) == 0:
        return s.copy()
    c = np.concatenate(([0.0], np.cumsum(s)))
    i = np.arange(1, len(s) + 1)
    lo = np.maximum(i - w, 0)
    return (c[i] - c[lo]) / (i - lo)
