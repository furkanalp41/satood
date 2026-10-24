"""T01: kanal sırası dondurulmuştur — yalnız sona ekleme serbest (veri kümesi geriye uyumluluğu)."""

from pathlib import Path

from satood.schema_gen import CHANNEL_NAMES, CHANNELS

LOCK = Path(__file__).resolve().parents[2] / "configs/channels.lock"


def locked_names() -> list[str]:
    lines = LOCK.read_text(encoding="utf-8").splitlines()
    return [ln.strip() for ln in lines if ln.strip() and not ln.startswith("#")]


def test_locked_channels_are_an_unchanged_prefix():
    locked = locked_names()
    assert len(CHANNEL_NAMES) >= len(locked), "dondurulmuş kanal silinmiş"
    assert CHANNEL_NAMES[: len(locked)] == locked, (
        "dondurulmuş kanal sırası değişmiş — yeni kanallar channels.yaml'ın SONUNA eklenmeli"
    )


def test_ranges_cover_slews():
    by_name = {c["name"]: c for c in CHANNELS}
    assert by_name["adcs.att_err"]["range"][1] >= 3.14  # güneş↔nadir geçişinde ~90° dönüş nominaldir
    assert by_name["adcs.gyro_x"]["range"][1] >= 0.0175  # ~1°/s dönüş hızı
