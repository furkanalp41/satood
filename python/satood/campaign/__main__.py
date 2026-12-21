"""Kampanya komut satırı (T22). Kullanım: python -m satood.campaign {plan,run,status} REÇETE …"""

from __future__ import annotations

import argparse
import json
import sys
from collections import Counter
from pathlib import Path

from satood.campaign.plan import load_recipe, make_plan, plan_digest
from satood.campaign.runner import BACKENDS, run_campaign, status


def _slice(text: str) -> slice:
    lo, _, hi = text.partition(":")
    return slice(int(lo) if lo else None, int(hi) if hi else None)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="python -m satood.campaign", description=__doc__)
    sub = ap.add_subparsers(dest="command", required=True)
    p_plan = sub.add_parser("plan", help="koşu listesini üret ve özetle (hiçbir şey koşturmaz)")
    p_plan.add_argument("recipe", type=Path)
    p_plan.add_argument("--out", type=Path, help="planı JSON Lines olarak yaz (satır başına bir params)")
    p_run = sub.add_parser("run", help="koşuları üret (kaldığı yerden devam eder)")
    p_run.add_argument("recipe", type=Path)
    p_run.add_argument("--raw", type=Path, required=True, help="ham koşu kökü")
    p_run.add_argument("--backend", choices=sorted(BACKENDS), default="host",
                       help="host: Trick'siz zamanlayıcı (geliştirme); trick: Docker'da Trick (veri kümesi)")
    p_run.add_argument("--jobs", type=int, default=1)
    p_run.add_argument("--runs", type=_slice, help="planın dilimi, ör. 0:20")
    p_run.add_argument("--convert-to", type=Path, help="partiler hâlinde dönüştür ve ham koşuları sil (T23)")
    p_run.add_argument("--version", help="veri kümesi sürümü (--convert-to ile zorunlu)")
    p_run.add_argument("--batch", type=int, default=120, help="--convert-to parti boyu (koşu)")
    p_status = sub.add_parser("status", help="planın ne kadarı üretilmiş")
    p_status.add_argument("recipe", type=Path)
    p_status.add_argument("--raw", type=Path, required=True)
    p_status.add_argument("--convert-to", type=Path)
    args = ap.parse_args(argv)

    recipe = load_recipe(args.recipe)
    if args.command == "plan":
        plan = make_plan(recipe)
        if args.out:
            args.out.write_text("".join(json.dumps(p, sort_keys=True) + "\n" for p in plan), encoding="utf-8")
        print(f"reçete {recipe.name} (hash {recipe.hash}): {len(plan)} koşu, plan özeti {plan_digest(plan)[:16]}")
        counts = Counter((p["regime"], p["faults"][0]["family"] if p["faults"] else "nominal") for p in plan)
        for (regime, what), n in counts.items():
            print(f"  {regime:<10} {what:<20} {n:>5}")
        return 0
    if args.command == "status":
        s = status(recipe, args.raw, args.convert_to)
        print(f"{s['done']}/{s['planned']} koşu tamam; hatalı: {len(s['failed'])} {s['failed'][:10]}")
        return 0 if s["done"] == s["planned"] else 1
    summary = run_campaign(recipe, args.raw, BACKENDS[args.backend](), jobs=args.jobs, select=args.runs,
                           convert_to=args.convert_to, version=args.version, batch=args.batch)
    print(f"{summary.planned} koşu: {summary.done} üretildi, {summary.skipped} zaten vardı, "
          f"{len(summary.failed)} hata, {len(summary.rejected)} ret; {summary.wall_s} s; "
          f"ön koşu artığı en çok {summary.max_residual_k:.3f} K")
    for rid, why in list(summary.failed.items())[:20]:
        print(f"  HATA {rid}: {why.splitlines()[0]}", file=sys.stderr)
    for rid, why in list(summary.rejected.items())[:20]:
        print(f"  RET  {rid}: {why[0]}", file=sys.stderr)
    return 0 if summary.ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
