#!/usr/bin/env python3
"""SatOOD görev planlayıcı — Claude Code oturumları için.

    plan.py brief                      # SessionStart hook metni (kim + bu hafta + sıradaki görev)
    plan.py next [--who K] [--task T] [--json]   # /basla için seçilen görev
    plan.py list [--who K]             # kişinin tüm görevleri ve durumları

Durum kaynakları (hepsi opsiyonel, erişilemeyen atlanır):
  planning/tasks.yaml status · GitHub'da kapalı "[Txx]" issue'lar · açık PR / yerel dal adlarında "Txx".
Kimlik: SATOOD_WHO ortam değişkeni > `gh api user` > git config user.email/name.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import re
import subprocess
import sys
import unicodedata
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TASK_RE = re.compile(r"\b(T\d+[a-z]?)\b", re.IGNORECASE)

try:
    import yaml
except ImportError:  # hook asla oturumu bozmamalı
    if len(sys.argv) > 1 and sys.argv[1] == "brief":
        print("SatOOD: görev planı okunamadı (PyYAML yok). Repo kökünde `uv sync` çalıştırın, sonra `/basla`.")
        sys.exit(0)
    raise


def sh(args: list[str], timeout: float = 8.0) -> str | None:
    try:
        r = subprocess.run(args, cwd=ROOT, capture_output=True, text=True, timeout=timeout)
    except (OSError, subprocess.TimeoutExpired):
        return None
    return r.stdout if r.returncode == 0 else None


def fold(s: str) -> str:
    s = unicodedata.normalize("NFKD", s.replace("ı", "i")).encode("ascii", "ignore").decode()
    return s.lower()


def load_plan() -> dict:
    return yaml.safe_load((ROOT / "planning/tasks.yaml").read_text(encoding="utf-8"))


def whoami(plan: dict) -> tuple[str | None, str]:
    people = plan["people"]
    env = os.environ.get("SATOOD_WHO")
    if env and env in people:
        return env, "SATOOD_WHO"
    login = (sh(["gh", "api", "user", "--jq", ".login"]) or "").strip()
    for key, p in people.items():
        if login and login.lower() == p["github"].lower():
            return key, f"gh:{login}"
    ident = fold((sh(["git", "config", "user.email"]) or "") + " " + (sh(["git", "config", "user.name"]) or ""))
    for key, p in people.items():
        if fold(p["github"]) in ident or fold(p["name"]) in ident or key in ident:
            return key, "git config"
    return None, f"bilinmiyor (gh login: {login or '—'})"


def github_state() -> tuple[set[str], dict[str, int], dict[str, str]]:
    """(kapalı görevler, görev→issue no, görev→açık PR url)"""
    closed: set[str] = set()
    numbers: dict[str, int] = {}
    prs: dict[str, str] = {}
    raw = sh(["gh", "issue", "list", "--state", "all", "--limit", "300", "--json", "number,title,state"])
    for i in json.loads(raw) if raw else []:
        m = re.match(r"\[(T\d+[a-z]?)\]", i["title"], re.IGNORECASE)
        if m:
            numbers[m.group(1).upper()] = i["number"]
            if i["state"] == "CLOSED":
                closed.add(m.group(1).upper())
    # Görev kimliği dal adında (feat/T15-...) veya kişisel dallarda PR başlığında (feat(T15): ...) aranır.
    raw = sh(["gh", "pr", "list", "--state", "open", "--json", "headRefName,title,url"])
    for p in json.loads(raw) if raw else []:
        for tid in TASK_RE.findall(p["headRefName"] + " " + p["title"]):
            prs[tid.upper()] = p["url"]
    return closed, numbers, prs


def local_branches() -> dict[str, str]:
    out: dict[str, str] = {}
    for b in (sh(["git", "branch", "--format=%(refname:short)"]) or "").split():
        for tid in TASK_RE.findall(b):
            out[tid.upper()] = b
    return out


def current_week(plan: dict, today: dt.date | None = None) -> int:
    today = today or dt.date.today()
    return max(1, (today - plan["start_date"]).days // 7 + 1)


def evaluate(plan: dict, who: str | None, online: bool = True) -> dict:
    closed, numbers, prs = github_state() if online else (set(), {}, {})
    branches = local_branches()
    phases = {p["id"]: p for p in plan["phases"]}
    week = current_week(plan)
    # Tüm eşleştirmeler büyük harfle (T1A ve T21a gibi kimlikler için)
    done = {t["id"].upper() for t in plan["tasks"] if t.get("status") == "done"} | closed
    rows = []
    for order, t in enumerate(plan["tasks"]):
        owners = list(plan["people"]) if t["owner"] == "both" else [t["owner"]]
        if who and who not in owners:
            continue
        ph = phases[t["phase"]]
        weeks = t.get("weeks") or ph["weeks"]  # görev kendi aralığını taşıyabilir (ör. erken son tarih)
        key = t["id"].upper()
        missing = [d for d in (t.get("deps") or []) if d.upper() not in done]
        if key in done or (who and who in (t.get("done_by") or [])):  # ortak görevde kişinin payı bitti
            state = "done"
        elif key in prs:
            state = "in_review"
        elif key in branches or t.get("status") == "started":
            state = "in_progress"
        elif missing:
            state = "blocked"
        elif weeks[0] > week:
            state = "later"
        else:
            state = "ready"
        prompt = ROOT / "planning/prompts" / f"{t['id']}.md"
        detail = "missing"
        if prompt.exists():
            m = re.search(r"^detail:\s*(\w+)", prompt.read_text(encoding="utf-8"), re.M)
            detail = m.group(1) if m else "full"
        rows.append({
            "id": t["id"], "title": t["title"], "phase": t["phase"], "weeks": weeks, "weight": t["weight"],
            "due": str(t["due"]) if t.get("due") else None,
            "days": t["days"], "state": state, "missing_deps": missing, "issue": numbers.get(key),
            "pr": prs.get(key), "branch": branches.get(key), "owners": owners,
            "prompt": str(prompt.relative_to(ROOT)), "prompt_detail": detail, "order": order,
            "this_week": weeks[0] <= week <= weeks[1],
        })
    return {"week": week, "rows": rows}


def pick(rows: list[dict], task: str | None) -> dict | None:
    if task:
        return next((r for r in rows if r["id"].upper() == task.upper()), None)
    # Sürenler önce, sonra hazırlar, sonra takvimden önde çalışılabilecekler ("later": fazı henüz başlamadı ama
    # bağımlılıkları tamam — blocked'dan ayrı). Hazırlar arasında son tarihi yakın olan; öndeyken ise planlanan
    # başlangıcı erken olan öne geçer (kritik yol takvimdeki sırayla ilerlesin).
    rank = {"in_progress": 0, "ready": 1, "later": 2}
    cands = [r for r in rows if r["state"] in rank]
    if not cands:
        return None

    def key(r: dict) -> tuple:
        due = r["due"] or "9999"
        if r["state"] == "later":
            return (rank["later"], r["weeks"][0], due, r["order"])
        return (rank[r["state"]], due, r["weeks"][0], r["order"])

    return min(cands, key=key)


STATE_TR = {"done": "✅ bitti", "in_review": "🔍 PR'da", "in_progress": "▶ sürüyor", "ready": "🟢 hazır",
            "blocked": "⛔ bekliyor", "later": "🕒 ileride"}


def fmt_row(r: dict) -> str:
    extra = f" (bekliyor: {', '.join(r['missing_deps'])})" if r["state"] == "blocked" else ""
    issue = f" #{r['issue']}" if r["issue"] else ""
    due = f" · son tarih {r['due']}" if r.get("due") and r["state"] != "done" else ""
    return f"- {r['id']}{issue} {r['title']} — {STATE_TR[r['state']]}{extra}{due}"


def cmd_brief(plan: dict) -> None:
    who, how = whoami(plan)
    ev = evaluate(plan, who)
    start = plan["start_date"] + dt.timedelta(weeks=ev["week"] - 1)
    lines = ["# SatOOD oturum özeti (SessionStart hook)", ""]
    if not who:
        lines += [f"Kullanıcı tanınamadı ({how}). İlk iş: kullanıcıya Furkan mı Büşra mı olduğunu sor; sonra "
                  "`/basla` akışını `--who furkan|busra` ile çalıştır.", ""]
    else:
        name = plan["people"][who]["name"]
        lines.append(f"Kullanıcı: **{name}** (@{plan['people'][who]['github']}, tanıma: {how}). "
                     f"Proje haftası: **{ev['week']}** ({start:%d.%m.%Y} haftası).")
        week_rows = [r for r in ev["rows"] if r["this_week"] or r["state"] in ("in_progress", "in_review")]
        lines += ["", "Bu haftanın görevleri:", *([fmt_row(r) for r in week_rows] or ["- (yok)"]), ""]
        nxt = pick(ev["rows"], None)
        if nxt:
            ahead = (f" — takvimden önde: fazı Hafta {nxt['weeks'][0]}'te başlıyor, bağımlılıkları tamam"
                     if nxt["state"] == "later" else "")
            lines.append(f"Önerilen sıradaki görev: **{nxt['id']} — {nxt['title']}** "
                         f"(prompt: `{nxt['prompt']}`, ayrıntı: {nxt['prompt_detail']}){ahead}.")
        else:
            lines.append("Şu an başlanabilir görev yok (hepsi bitti, PR'da ya da bağımlılık bekliyor).")
    lines.append("")
    if os.environ.get("SATOOD_NO_AUTOSTART") == "1":
        lines.append("Otomatik başlatma kapalı (SATOOD_NO_AUTOSTART=1): yalnızca kullanıcının isteğini yap.")
    else:
        lines += [
            "Talimat: Kullanıcının ilk mesajı bir selamlama, 'başla', boş/genel bir şeyse veya `/basla` ise, bu özeti "
            "2-3 satırla Türkçe sun ve hemen `basla` skill akışını önerilen görevle başlat. Kullanıcı açıkça başka "
            "bir iş isterse o işi yap; görev akışını sonra hatırlat.",
        ]
    print("\n".join(lines))


def main() -> None:
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("brief")
    n = sub.add_parser("next")
    n.add_argument("--who")
    n.add_argument("--task")
    n.add_argument("--json", action="store_true")
    li = sub.add_parser("list")
    li.add_argument("--who")
    a = ap.parse_args()
    plan = load_plan()
    if a.cmd == "brief":
        cmd_brief(plan)
        return
    who = a.who or whoami(plan)[0]
    if who and who not in plan["people"]:
        sys.exit(f"bilinmeyen kişi: {who} (seçenekler: {', '.join(plan['people'])})")
    ev = evaluate(plan, who)
    if a.cmd == "list":
        print(f"hafta {ev['week']} — {who or 'herkes'}")
        print("\n".join(fmt_row(r) for r in ev["rows"]))
        return
    chosen = pick(ev["rows"], a.task)
    others = [r["github"] for k, r in plan["people"].items() if k != who]
    out = {"who": who, "week": ev["week"], "task": chosen, "reviewers": others,
           "this_week": [r for r in ev["rows"] if r["this_week"]]}
    if a.json:
        print(json.dumps(out, ensure_ascii=False, indent=2, default=str))
    elif chosen:
        print(fmt_row(chosen), f"\nprompt: {chosen['prompt']}")
    else:
        print("başlanabilir görev yok")


if __name__ == "__main__":
    main()
