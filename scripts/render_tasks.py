#!/usr/bin/env python3
"""planning/tasks.yaml -> docs/TASKS.md (görev dağılımı, faz tabloları, Gantt)."""
from __future__ import annotations

import datetime as dt
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
WEIGHT = {"heavy": "🔴", "medium": "🟠", "light": "🟢"}


def week_range(start: dt.date, w0: int, w1: int) -> tuple[dt.date, dt.date]:
    return start + dt.timedelta(weeks=w0 - 1), start + dt.timedelta(weeks=w1, days=-1)


def main() -> None:
    plan = yaml.safe_load((ROOT / "planning/tasks.yaml").read_text(encoding="utf-8"))
    start = plan["start_date"]
    people = plan["people"]
    tasks = plan["tasks"]

    def owners(t: dict) -> list[str]:
        return list(people) if t["owner"] == "both" else [t["owner"]]

    out: list[str] = [
        "# Görev Dağılımı",
        "",
        "> Bu dosya `planning/tasks.yaml`'dan **üretilir** (`python3 scripts/render_tasks.py`). Elle düzenlemeyin.",
        "> Canlı durum GitHub Issues/Projects'te izlenir; plan değişikliği = `tasks.yaml` PR'ı.",
        "",
        "Ağırlık: 🔴 ağır · 🟠 orta · 🟢 hafif. Gün = tahmini kişi-gün.",
        "",
        "## Kişi başı yük",
        "",
        "| Kişi | GitHub | Görev | Kişi-gün | 🔴 | 🟠 | 🟢 |",
        "|---|---|---|---|---|---|---|",
    ]
    for key, p in people.items():
        mine = [t for t in tasks if key in owners(t)]
        cnt = {w: sum(t["weight"] == w for t in mine) for w in WEIGHT}
        days = sum(t["days"] for t in mine)
        out.append(
            f"| {p['name']} | @{p['github']} | {len(mine)} | {days} "
            f"| {cnt['heavy']} | {cnt['medium']} | {cnt['light']} |"
        )

    out += ["", "## Zaman çizelgesi", "", "```mermaid", "gantt", "    dateFormat YYYY-MM-DD", "    axisFormat %d %b"]
    for ph in plan["phases"]:
        a, b = week_range(start, *ph["weeks"])
        out.append(f"    section {ph['id']}")
        out.append(f"    {ph['title']} :{ph['id'].lower()}, {a}, {b + dt.timedelta(days=1)}")
    out += ["```", ""]

    for ph in plan["phases"]:
        a, b = week_range(start, *ph["weeks"])
        out += [
            f"## {ph['id']} — {ph['title']}",
            "",
            f"**Hafta {ph['weeks'][0]}–{ph['weeks'][1]}** ({a:%d.%m.%Y} – {b:%d.%m.%Y}) · "
            f"Kilometre taşı: **{ph['milestone']}**",
            "",
            f"Çıkış ölçütü: {ph['exit']}",
            "",
            "| ID | Görev | Sahip | Ağ. | Gün | Bağımlılık | Durum |",
            "|---|---|---|---|---|---|---|",
        ]
        for t in (t for t in tasks if t["phase"] == ph["id"]):
            who = " + ".join(people[o]["name"] for o in owners(t))
            deps = ", ".join(t.get("deps") or []) or "—"
            status = {"started": "▶ başladı", "done": "✅"}.get(t.get("status", ""), "⏳")
            when = f" · Hafta {t['weeks'][0]}–{t['weeks'][1]}" if t.get("weeks") else ""
            when += f" · **son tarih {t['due']:%d.%m.%Y}**" if t.get("due") else ""
            out.append(
                f"| {t['id']} | **{t['title']}**{when}<br/><sub>{t.get('desc', '')}</sub> | {who} "
                f"| {WEIGHT[t['weight']]} | {t['days']} | {deps} | {status} |"
            )
        out.append("")

    out += [
        "## Çalışma düzeni",
        "",
        "- **Haftalık senkron** (30 dk, pazartesi): geçen hafta / bu hafta / engeller; `tasks.yaml` güncellenir.",
        "- Her görev = 1 issue = 1 dal (`feat/T15-eps-model`) = 1 PR; PR'ı **diğer kişi** inceler.",
        "- Ağır (🔴) görevler Furkan'da; Büşra'nın görevleri ağır görevlerin arayüzlerine bağlı olduğunda,",
        "  arayüz (başlık dosyası + test iskeleti) **önce** birleştirilir, gövde sonra yazılır.",
        "- Bir görev 2 günden fazla bloke olursa issue'ya `blocked` etiketi + haftalık senkronda yeniden dağıtım.",
        "",
    ]
    (ROOT / "docs/TASKS.md").write_text("\n".join(out), encoding="utf-8")
    print("docs/TASKS.md yazıldı")


if __name__ == "__main__":
    main()
