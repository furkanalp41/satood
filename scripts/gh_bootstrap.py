#!/usr/bin/env python3
"""planning/tasks.yaml -> GitHub label + milestone + issue (gh CLI ile).

    python3 scripts/gh_bootstrap.py --repo furkanalp41/satood            # kuru çalıştırma (ne yapılacağını yazar)
    python3 scripts/gh_bootstrap.py --repo furkanalp41/satood --apply    # uygula
    python3 scripts/gh_bootstrap.py --repo furkanalp41/satood --sync-bodies --apply  # gövde<-prompts

Tekrar çalıştırmak güvenlidir: başlığı "[Txx]" ile başlayan issue varsa atlanır.
Atama (assignee) yalnızca davet kabul edilmişse çalışır; edilmemişse issue atamasız açılır.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import subprocess
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
LABELS = {
    "weight:heavy": "b60205", "weight:medium": "fbca04", "weight:light": "0e8a16",
    "area:sim": "1d76db", "area:faults": "5319e7", "area:data": "006b75", "area:ml": "d93f0b",
    "area:exp": "c5def5", "area:paper": "bfdadc", "area:infra": "ededed", "area:interface": "f9d0c4",
    "blocked": "000000",
}


def gh(args: list[str], apply: bool, capture: bool = False) -> str:
    if not apply and not capture:
        print("DRY:", " ".join(args))
        return ""
    r = subprocess.run(["gh", *args], check=True, text=True, capture_output=True)
    return r.stdout


def prompt_body(task_id: str) -> str:
    """planning/prompts/<ID>.md (frontmatter'sız) + Claude kullanım notu -> issue gövdesi."""
    text = (ROOT / "planning/prompts" / f"{task_id}.md").read_text(encoding="utf-8")
    if text.startswith("---"):
        text = text.split("---", 2)[2].lstrip()
    return "\n".join([
        f"> 🤖 **Claude ile çalış:** repo kökünde `claude \"/basla {task_id}\"` — oturum bu talimatı "
        f"`planning/prompts/{task_id}.md`'den yükler. Bu gövde o dosyadan senkronlanır; düzenlemeyi dosyada yapın.",
        "",
        text,
    ])


def sync_bodies(repo: str, apply: bool) -> None:
    issues = json.loads(gh(["issue", "list", "-R", repo, "--state", "all", "--limit", "500",
                            "--json", "number,title,body"], True, capture=True))
    for i in issues:
        if not i["title"].startswith("[T"):
            continue
        tid = i["title"][1:].split("]")[0]
        if not (ROOT / "planning/prompts" / f"{tid}.md").exists():
            continue
        body = prompt_body(tid)
        if body.strip() == (i["body"] or "").strip():
            continue
        if apply:
            gh(["issue", "edit", str(i["number"]), "-R", repo, "--body", body], True)
            print(f"güncellendi: #{i['number']} {tid}")
        else:
            print(f"DRY: #{i['number']} {tid} gövdesi güncellenecek")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", required=True)
    ap.add_argument("--apply", action="store_true")
    ap.add_argument("--sync-bodies", action="store_true", help="issue gövdelerini planning/prompts'tan güncelle")
    a = ap.parse_args()
    if a.sync_bodies:
        sync_bodies(a.repo, a.apply)
        return
    plan = yaml.safe_load((ROOT / "planning/tasks.yaml").read_text(encoding="utf-8"))
    start = plan["start_date"]
    people = plan["people"]
    phase_by_id = {p["id"]: p for p in plan["phases"]}

    for name, color in LABELS.items():
        gh(["label", "create", name, "--color", color, "--force", "-R", a.repo], a.apply)

    existing_ms = {}
    if a.apply:
        existing_ms = {m["title"]: m["number"] for m in json.loads(
            gh(["api", f"repos/{a.repo}/milestones?state=all&per_page=100"], True, capture=True))}
    for ph in plan["phases"]:
        if ph["milestone"] in existing_ms:
            continue
        due = start + dt.timedelta(weeks=ph["weeks"][1], days=-1)
        gh(["api", f"repos/{a.repo}/milestones", "-f", f"title={ph['milestone']}",
            "-f", f"description={ph['id']} — {ph['title']}. Çıkış: {ph['exit']}",
            "-f", f"due_on={due}T23:59:59Z"], a.apply)

    titles = set()
    collaborators = set()
    if a.apply:
        titles = {i["title"].split("]")[0] + "]" for i in json.loads(
            gh(["issue", "list", "-R", a.repo, "--state", "all", "--limit", "500", "--json", "title"],
               True, capture=True))}
        collaborators = {c["login"].lower() for c in json.loads(
            gh(["api", f"repos/{a.repo}/collaborators"], True, capture=True))}

    for t in plan["tasks"]:
        tag = f"[{t['id']}]"
        if tag in titles:
            continue
        owners = list(people) if t["owner"] == "both" else [t["owner"]]
        logins = [people[o]["github"] for o in owners]
        body = "\n".join([
            t.get("desc", ""),
            "",
            f"**Faz:** {t['phase']} — {phase_by_id[t['phase']]['title']}",
            f"**Sahip:** {', '.join('@' + x for x in logins)} · **Ağırlık:** {t['weight']} "
            f"· **Tahmin:** {t['days']} kişi-gün",
            f"**Bağımlılık:** {', '.join(t.get('deps') or []) or '—'}",
            "",
            "Kaynak: `planning/tasks.yaml` · Kabul ölçütü: ilgili gereksinim testleri yeşil + diğer kişinin PR onayı.",
        ])
        args = ["issue", "create", "-R", a.repo, "--title", f"{tag} {t['title']}", "--body", body,
                "--milestone", phase_by_id[t["phase"]]["milestone"],
                "--label", f"weight:{t['weight']}", "--label", f"area:{t['area']}"]
        for login in logins:
            if not a.apply or login.lower() in collaborators:
                args += ["--assignee", login]
        gh(args, a.apply)


if __name__ == "__main__":
    main()
