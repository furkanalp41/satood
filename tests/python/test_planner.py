"""Görev planlayıcı seçim mantığı (scripts/claude/plan.py) — ağsız (GitHub sorgusu yok)."""

import datetime as dt
import importlib.util
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("plan", ROOT / "scripts/claude/plan.py")
plan_mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(plan_mod)


def make_plan(start: dt.date) -> dict:
    return {
        "start_date": start,
        "people": {"a": {"github": "a", "name": "A"}, "b": {"github": "b", "name": "B"}},
        "phases": [{"id": "F0", "weeks": [1, 2]}, {"id": "F1", "weeks": [3, 9]}],
        "tasks": [
            {"id": "T1", "phase": "F0", "owner": "both", "title": "ortak", "weight": "light", "days": 1,
             "done_by": ["b"]},
            {"id": "T2", "phase": "F0", "owner": "a", "title": "bitti", "weight": "light", "days": 1, "status": "done"},
            {"id": "T3", "phase": "F1", "owner": "b", "title": "önde", "weight": "medium", "days": 3, "deps": ["T2"]},
            {"id": "T4", "phase": "F1", "owner": "b", "title": "bloke", "weight": "medium", "days": 3, "deps": ["T9"]},
            {"id": "T5", "phase": "F1", "owner": "b", "title": "son tarihli", "weight": "light", "days": 1,
             "weeks": [4, 5], "due": dt.date(2027, 1, 1)},
        ],
    }


def rows_for(who: str, start: dt.date) -> list[dict]:
    return plan_mod.evaluate(make_plan(start), who, online=False)["rows"]


def test_shared_task_done_for_one_person_only():
    today = dt.date.today()
    state = {r["id"]: r["state"] for r in rows_for("b", today)}
    assert state["T1"] == "done"
    assert {r["id"]: r["state"] for r in rows_for("a", today)}["T1"] == "ready"


def test_working_ahead_picks_unblocked_task_with_earliest_planned_start():
    today = dt.date.today()  # week 1: F1 has not started
    rows = rows_for("b", today)
    state = {r["id"]: r["state"] for r in rows}
    assert state["T3"] == "later" and state["T4"] == "blocked" and state["T5"] == "later"
    assert plan_mod.pick(rows, None)["id"] == "T3"  # planned week 3 before the week-4 task with a due date
    rows = [r for r in rows if r["id"] != "T3"]
    assert plan_mod.pick(rows, None)["id"] == "T5"  # never the blocked T4


def test_due_date_orders_ready_tasks():
    start = dt.date.today() - dt.timedelta(weeks=3)  # week 4: both F1 tasks are ready
    rows = rows_for("b", start)
    assert plan_mod.pick(rows, None)["id"] == "T5"


def test_ready_beats_later():
    start = dt.date.today() - dt.timedelta(weeks=2)  # week 3: F1 started
    rows = [r for r in rows_for("b", start) if r["id"] != "T5"]
    assert {r["id"]: r["state"] for r in rows}["T3"] == "ready"
    assert plan_mod.pick(rows, None)["id"] == "T3"
