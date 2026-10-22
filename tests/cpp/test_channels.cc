// ADR-002: generated channel metadata is internally consistent.
#include <gtest/gtest.h>

#include <set>
#include <string>

#include "telemetry/include/TelemetryBus.hh"
#include "telemetry/include/channels_meta_gen.hh"

TEST(Channels, MetadataConsistent) {
    std::set<std::string> names;
    for (int i = 0; i < CH_COUNT; ++i) {
        const auto& m = satood::kChannelMeta[i];
        EXPECT_TRUE(names.insert(m.name).second) << m.name;
        EXPECT_LT(m.range_lo, m.range_hi) << m.name;
        if (m.kind == satood::KIND_SENSOR) {
            EXPECT_GT(m.sigma_ref, 0.0) << m.name;
        }
    }
    EXPECT_GE(CH_COUNT, 40);  // SIM-12
}

TEST(Channels, BusClearsToNoFault) {
    TelemetryBus b;
    b.value[CH_EPS_BUS_VOLTAGE] = 7.4;
    b.clear();
    EXPECT_EQ(b.value[CH_EPS_BUS_VOLTAGE], 0.0);
    EXPECT_EQ(b.fault_family, FF_NONE);
    EXPECT_EQ(b.fault_id, -1);
}
