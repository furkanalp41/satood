#!/usr/bin/env python3
"""planning/tasks.yaml -> eksik planning/prompts/Txx.md dosyaları (stub). Var olan dosyaya DOKUNMAZ.

Stub, faz başında sahibi tarafından elle detaylandırılır (`detail: stub` -> `detail: full`).
"""

from __future__ import annotations

from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
WEIGHT = {"heavy": "🔴", "medium": "🟠", "light": "🟢"}
AREA_DOCS = {
    "sim": "docs/ARCHITECTURE.md §4 (simülatör), docs/INTERFACES.md, CONTRIBUTING.md C++ kuralları",
    "faults": "docs/ARCHITECTURE.md §5, docs/FAULT_MODEL.md, configs/faults.yaml",
    "data": "docs/ARCHITECTURE.md §6, python/satood/io/",
    "ml": "docs/ARCHITECTURE.md §7, docs/EVALUATION_PROTOCOL.md, configs/splits.yaml",
    "exp": "docs/FAULT_MODEL.md §3, docs/EVALUATION_PROTOCOL.md, experiments/",
    "paper": "paper/, docs/notes/RELATED_WORK.md, docs/EVALUATION_PROTOCOL.md §5",
    "infra": "Makefile, docker/, .github/workflows/",
    "interface": "docs/ARCHITECTURE.md §2–3, docs/DECISIONS.md",
}


def stub(t: dict, plan: dict) -> str:
    people = plan["people"]
    owners = list(people) if t["owner"] == "both" else [t["owner"]]
    others = [p for k, p in people.items() if k not in owners] or list(people.values())
    deps = ", ".join(t.get("deps") or []) or "—"
    owner_names = " + ".join(people[o]["name"] for o in owners)
    reviewers = ", ".join("@" + p["github"] for p in others)
    return f"""---
id: {t['id']}
detail: stub
---
# {t['id']} — {t['title']}

> ⚠️ **Stub prompt** — `planning/tasks.yaml`'dan üretildi. Başlamadan önce kişiyle birlikte bu dosyayı
> detaylandır (Amaç/Teslimatlar/Testler/Kabul), `detail: full` yap ve aynı dalda commit et.

**Sahip:** {owner_names} · **Faz:** {t['phase']} · **Ağırlık:** {WEIGHT[t['weight']]} · \
**Tahmin:** {t['days']} gün · **Bağımlılık:** {deps}

## Amaç
{t.get('desc', '')}

## Önce oku
{AREA_DOCS.get(t['area'], 'docs/ARCHITECTURE.md')}; ilgili gereksinimler `docs/REQUIREMENTS.md`.

## Teslimatlar
- (detaylandır)

## Kabul ölçütleri
- [ ] İlgili gereksinim testleri yeşil (`make check`)
- [ ] Diğer kişinin PR onayı

## Teslim
Dal: `feat/{t['id']}-<kısa-ad>` · `Closes #<{t['id']} issue>` · İnceleyen: {reviewers}.
"""


def main() -> None:
    plan = yaml.safe_load((ROOT / "planning/tasks.yaml").read_text(encoding="utf-8"))
    out_dir = ROOT / "planning/prompts"
    out_dir.mkdir(parents=True, exist_ok=True)
    made = 0
    for t in plan["tasks"]:
        path = out_dir / f"{t['id']}.md"
        if not path.exists():
            path.write_text(stub(t, plan), encoding="utf-8")
            made += 1
    print(f"{made} stub prompt üretildi ({out_dir.relative_to(ROOT)})")


if __name__ == "__main__":
    main()
