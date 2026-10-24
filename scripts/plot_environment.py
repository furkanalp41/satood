#!/usr/bin/env python3
"""RUN_nominal çevre sinyallerinin V&V grafiği (T11). Çıktı commit edilmez.

    make run-nominal
    uv run --with matplotlib python scripts/plot_environment.py [çıktı.png]
"""

from __future__ import annotations

import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
import pandas as pd  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]


def main() -> None:
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "results/plots/environment_nominal.png"
    out.parent.mkdir(parents=True, exist_ok=True)
    df = pd.read_csv(ROOT / "sim/RUN_nominal/log_orbit.csv")
    df.columns = [c.split(" {")[0] for c in df.columns]
    t = df["sys.exec.out.time"] / 60.0
    r = df[[f"sig.env.r_eci[{i}]" for i in range(3)]].to_numpy()
    b = df[[f"sig.env.b_eci[{i}]" for i in range(3)]].to_numpy() * 1e6
    lat = np.degrees(np.arcsin(r[:, 2] / np.linalg.norm(r, axis=1)))

    fig, ax = plt.subplots(4, 1, figsize=(9, 8), sharex=True)
    ax[0].fill_between(t, 0, df["sig.env.eclipse"], step="post", color="0.3")
    ax[0].set_ylabel("tutulma")
    ax[0].set_title("RUN_nominal çevre sinyalleri (500 km SSO, LTAN 10:30, epoch 2027-01-01)")
    ax[1].plot(t, lat)
    ax[1].set_ylabel("enlem [°]")
    ax[2].plot(t, b, lw=1)
    ax[2].plot(t, np.linalg.norm(b, axis=1), "k", lw=1.5, label="|B|")
    ax[2].set_ylabel("B_ECI [µT]")
    ax[2].legend(["x", "y", "z", "|B|"], ncol=4, fontsize=8)
    ax[3].plot(t, np.degrees(df["sig.env.beta"]))
    ax[3].set_ylabel("β [°]")
    ax[3].set_xlabel("zaman [dk]")
    for a in ax:
        a.grid(alpha=0.3)
    fig.tight_layout()
    fig.savefig(out, dpi=110)
    print(out)


if __name__ == "__main__":
    main()
