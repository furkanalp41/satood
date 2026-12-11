"""T20: faults.yaml'dan üretilen tablolar (bileşen hedef kimlikleri, scale kalibrasyon noktası)."""

from satood.schema_gen import (
    CHANNEL_INDEX,
    CHANNELS,
    COMPONENT_TARGETS,
    FAULT_FAMILIES,
    FAULT_LAYERS,
    FAULT_TARGETS,
    SCALE_REFERENCE,
)


def test_component_ids_do_not_overlap_channel_ids():
    # fault_target etiketi tek başına hedefi tanımlamalı: kanal 0…49, bileşen 100'den başlar.
    ids = list(COMPONENT_TARGETS.values())
    assert ids == list(range(100, 100 + len(ids)))
    assert min(ids) > max(CHANNEL_INDEX.values())
    assert not set(COMPONENT_TARGETS) & set(CHANNEL_INDEX)


def test_every_component_family_lists_its_targets_and_no_sensor_family_does():
    component = {f for f, layer in FAULT_LAYERS.items() if layer == "component"}
    assert set(FAULT_TARGETS) == component
    assert len(component) == 6 and len(FAULT_FAMILIES) == 12
    listed = [t for targets in FAULT_TARGETS.values() for t in targets]
    assert sorted(listed) == sorted(COMPONENT_TARGETS)  # her hedef tam bir ailede
    # Kimlikler ailelerin sırasıyla ardışık: enjektör aile başına [ilk, ilk + adet) aralığını denetler.
    assert [COMPONENT_TARGETS[t] for t in listed] == sorted(COMPONENT_TARGETS.values())


def test_campaign_targets_are_a_subset_and_c1_skips_the_dark_body_panels():
    # T21b: +X and +Y body panels produce ~0 W in Sun pointing; a C1 fault there leaves no trace, so the campaign
    # (T22) samples only -Y and the deployable array. The full target list keeps the ComponentId order.
    import yaml

    from satood.vv import ROOT

    families = {f["name"]: f for f in yaml.safe_load((ROOT / "configs" / "faults.yaml").read_text())["families"]}
    for f in families.values():
        sub = f.get("campaign_targets", f.get("targets", []))
        assert set(sub) <= set(f.get("targets", sub))
    assert families["solar_degradation"]["campaign_targets"] == ["panel_my", "panel_dep"]
    assert families["solar_degradation"]["targets"] == ["panel_px", "panel_py", "panel_my", "panel_dep"]


def test_scale_reference_is_set_exactly_for_the_temperature_channels():
    celsius = {c["name"] for c in CHANNELS if c["unit"] == "degC"}
    assert set(SCALE_REFERENCE) == celsius
    assert set(SCALE_REFERENCE.values()) == {25.0}
