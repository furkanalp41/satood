"""Genelleme farkı (FAULT_MODEL §3).

    Gap_m     = M_m(ID-test) − M_m(OOD-test)
    NormGap_m = Gap_m / M_m(ID-test)
    RelRob    = Gap_sup − Gap_unsup        (> 0 ⇒ denetimsiz daha dayanıklı)

Denetimsiz model hiçbir arızayı görmediği için `Gap_unsup` saf aile zorluğu farkını ölçer; RelRob bu zorluğu
denetimli modelin farkından çıkararak "aileyi görmemiş olmanın" bedelini ayırır.
"""

from __future__ import annotations

import numpy as np


def gap(m_id: float, m_ood: float) -> float:
    return float(m_id - m_ood)


def norm_gap(m_id: float, m_ood: float) -> float:
    return gap(m_id, m_ood) / m_id if m_id != 0 else np.nan


def rel_rob(gap_sup: float, gap_unsup: float) -> float:
    return float(gap_sup - gap_unsup)
