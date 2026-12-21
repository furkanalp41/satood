"""Kampanya üreteci ve koşucusu (T22; DS-01, DS-02). Ayrıntı: docs/notes/CAMPAIGN.md.

    python -m satood.campaign plan   configs/campaign/small.yaml
    python -m satood.campaign run    configs/campaign/small.yaml --raw raw/small --jobs 8
    python -m satood.campaign status configs/campaign/small.yaml --raw raw/small
"""

from satood.campaign.plan import Recipe, load_recipe, make_plan, parse_recipe, plan_digest
from satood.campaign.runner import HostBackend, Summary, TrickBackend, run_campaign, status

__all__ = ["HostBackend", "Recipe", "Summary", "TrickBackend", "load_recipe", "make_plan", "parse_recipe",
           "plan_digest", "run_campaign", "status"]
