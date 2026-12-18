// The browser build's C interface (web/src/satood_wasm.cc), compiled natively.
//
// CI has no Emscripten, so without this test a change to Spacecraft, ComponentFaults or the channel order
// could break the web build silently. The criteria mirror web/test/smoke.mjs; the page's hard-coded channel
// and row-field names (web/app.js) are checked against the interface as well.
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "common/include/interfaces.hh"
#include "eps/include/Eps.hh"
#include "thermal/include/Thermal.hh"

extern "C" {
void sat_configure(double seed, double ltan_hours, double soc0);
void sat_reset();
int sat_step(int seconds);
double* sat_rows();
int sat_row_size();
double sat_time();
int sat_row_offset(const char* name);
int sat_channel_count();
const char* sat_channel_name(int c);
int sat_add_sensor_fault(int channel, int kind, double severity, double t_on, double t_off);
int sat_add_component_fault(int kind, int index, double value, double t_on, double t_off);
void sat_remove_fault(int id);
void sat_clear_faults();
int sat_panel_count();
double sat_panel_area(int i);
double sat_panel_normal(int i, int axis);
int sat_face_count();
double sat_face_area(int f);
}

namespace {

int channel(const char* name) {
    for (int c = 0; c < sat_channel_count(); ++c)
        if (std::strcmp(sat_channel_name(c), name) == 0) return c;
    return -1;
}

// Offset of a measured channel inside a row.
int ch(const char* name) { return sat_row_offset("channels") + channel(name); }

void start(double seed = 1.0) {
    sat_configure(seed, 10.5, 0.8);
    sat_reset();
}

// Advance and return the last row.
std::vector<double> run(int seconds) {
    const int n = sat_step(seconds);
    const double* rows = sat_rows();
    const int size = sat_row_size();
    const double* last = rows + static_cast<size_t>(n > 0 ? n - 1 : 0) * size;
    return std::vector<double>(last, last + size);
}

}  // namespace

TEST(WebApi, PageNamesExistInTheInterface) {
    start();
    // Row fields read by web/app.js.
    for (const char* field : {"channels", "soc_true", "true_att_err", "est_att_err", "eclipse", "beta", "r_eci", "v_eci",
                              "sun_eci", "q_b_i", "panel_power", "load_power", "temp_true", "load_shed", "pointing",
                              "payload_enable", "safe_entries", "safe_reason", "buffer_mbit", "data_generated",
                              "data_downlinked", "fault_active"}) {
        EXPECT_GE(sat_row_offset(field), 0) << field;
        EXPECT_LT(sat_row_offset(field), sat_row_size()) << field;
    }
    EXPECT_EQ(sat_row_offset("no_such_field"), -1);
    // Channels named in web/app.js (charts, status strip, 3D scene, fault scenarios).
    for (const char* name : {"adcs.att_err", "adcs.gyro_x", "adcs.gyro_y", "adcs.gyro_z", "adcs.mag_x", "adcs.rw1_speed",
                             "adcs.rw2_speed", "adcs.rw3_speed", "adcs.sun_x", "com.tx_on", "eps.batt_current",
                             "eps.batt_soc_est", "eps.bus_voltage", "eps.load_current", "eps.sa_dep_current",
                             "eps.sa_my_current", "eps.sa_px_current", "eps.sa_py_current", "fsw.mode", "pl.buffer_fill",
                             "pl.detector_temp", "pl.state", "th.heater_on", "th.t_batt", "th.t_mx", "th.t_my", "th.t_mz",
                             "th.t_obc", "th.t_payload", "th.t_px", "th.t_py", "th.t_pz", "th.t_rw"}) {
        EXPECT_GE(channel(name), 0) << name;
    }
}

TEST(WebApi, SceneGeometryComesFromTheModels) {
    // web/scene3d.js builds the spacecraft from these values instead of keeping its own copy (PR #74 review).
    // The interface must return the model parameters, and the parameters must have the properties the drawing
    // relies on. If this test fails after a model change, look at "güneş panelleri" and bodyHalf in scene3d.js.
    start();
    const Eps eps;
    const Thermal thermal;
    ASSERT_EQ(sat_panel_count(), PANEL_COUNT);
    ASSERT_EQ(sat_face_count(), TH_FACE_COUNT);
    for (int i = 0; i < PANEL_COUNT; ++i) {
        EXPECT_EQ(sat_panel_area(i), eps.p.panel_area[i]) << "panel " << i;
        for (int k = 0; k < 3; ++k) EXPECT_EQ(sat_panel_normal(i, k), eps.p.panel_normal_b[i][k]) << "panel " << i;
    }
    for (int f = 0; f < TH_FACE_COUNT; ++f) EXPECT_EQ(sat_face_area(f), thermal.p.face_area[f]) << "face " << f;
    EXPECT_EQ(sat_panel_area(-1), 0.0);
    EXPECT_EQ(sat_panel_area(PANEL_COUNT), 0.0);
    EXPECT_EQ(sat_panel_normal(0, 3), 0.0);
    EXPECT_EQ(sat_face_area(TH_FACE_COUNT), 0.0);

    // 1. The body is a box: opposite faces have equal areas, and the box the scene derives from them
    //    (hx = sqrt(Ay Az / Ax) / 2, ...) is the 6U platform of ARCHITECTURE 4.1. The scene's fittings (antennas,
    //    sensors, lens) are placed for this body.
    const double ax = sat_face_area(TH_PX), ay = sat_face_area(TH_PY), az = sat_face_area(TH_PZ);
    EXPECT_EQ(sat_face_area(TH_MX), ax);
    EXPECT_EQ(sat_face_area(TH_MY), ay);
    EXPECT_EQ(sat_face_area(TH_MZ), az);
    EXPECT_NEAR(std::sqrt(ay * az / ax), 0.100, 1e-9);
    EXPECT_NEAR(std::sqrt(ax * az / ay), 0.226, 1e-9);
    EXPECT_NEAR(std::sqrt(ax * ay / az), 0.366, 1e-9);

    // 2. Every panel is a whole number of Azur 3G30 cells (30.18 cm2, EPS_MODEL 3): the scene draws
    //    round(area / cell) cells. 16 on +X, 8 on +Y and -Y, 12 on the deployable string.
    const double cell = 30.18e-4;
    const int expected[PANEL_COUNT] = {16, 8, 8, 12};
    for (int i = 0; i < PANEL_COUNT; ++i) {
        const double n = sat_panel_area(i) / cell;
        EXPECT_NEAR(n, std::round(n), 1e-9) << "panel " << i;
        EXPECT_EQ(std::lround(n), expected[i]) << "panel " << i;
    }
    EXPECT_EQ(std::lround(sat_panel_area(PANEL_DEP) / cell) % 2, 0);  // two equal wings

    // 3. Normals are unit vectors along a body axis; the body panels sit on +X, +Y, -Y, the wings face +Z (the
    //    Sun-pointing axis).
    const double normals[PANEL_COUNT][3] = {{1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}};
    for (int i = 0; i < PANEL_COUNT; ++i)
        for (int k = 0; k < 3; ++k) EXPECT_EQ(sat_panel_normal(i, k), normals[i][k]) << "panel " << i << " axis " << k;
}

TEST(WebApi, SceneInputsArePhysical) {
    // What the 3D scene draws: position at orbit radius, unit Sun vector, unit quaternion, 10 node temperatures.
    start();
    const std::vector<double> row = run(600);
    const double* r = &row[sat_row_offset("r_eci")];
    const double* s = &row[sat_row_offset("sun_eci")];
    const double* q = &row[sat_row_offset("q_b_i")];
    EXPECT_NEAR(std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]), 6.871e6, 2.0e4);  // metres
    EXPECT_NEAR(std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]), 1.0, 1e-9);
    EXPECT_NEAR(std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]), 1.0, 1e-9);
    for (int k = 0; k < 10; ++k) {
        const double t = row[sat_row_offset("temp_true") + k];
        EXPECT_GT(t, -60.0) << "node " << k;
        EXPECT_LT(t, 80.0) << "node " << k;
    }
    // The page opens at t = 510 s expecting the first exposure to be running in sunlight.
    start();
    const std::vector<double> open = run(510);
    EXPECT_EQ(std::lround(open[ch("pl.state")]), 2);
    EXPECT_LT(open[sat_row_offset("eclipse")], 0.5);
}

TEST(WebApi, NominalTwoOrbitsMeetTheSmokeCriteria) {
    start();
    double soc_min = 1.0, soc_max = 0.0;
    std::vector<double> row;
    for (int k = 0; k < 114; ++k) {
        row = run(100);
        soc_min = std::min(soc_min, row[sat_row_offset("soc_true")]);
        soc_max = std::max(soc_max, row[sat_row_offset("soc_true")]);
    }
    EXPECT_DOUBLE_EQ(sat_time(), 11400.0);
    EXPECT_EQ(row[sat_row_offset("safe_entries")], 0.0);
    EXPECT_NEAR(row[sat_row_offset("data_generated")], 12000.0, 1e-6);
    EXPECT_NEAR(row[sat_row_offset("data_downlinked")], 12000.0, 1e-6);
    EXPECT_GT(soc_min, 0.75);
    EXPECT_LE(soc_max, 1.0);
    EXPECT_EQ(row[sat_row_offset("fault_active")], 0.0);
}

TEST(WebApi, DemoFaultsActAndCanBeRemoved) {
    // A battery thermistor reading +55 degC (550 sigma) sends a healthy spacecraft to SAFE.
    start();
    run(510);
    const int id = sat_add_sensor_fault(channel("th.t_batt"), 0, 550.0, sat_time(), -1.0);
    ASSERT_GT(id, 0);
    std::vector<double> row = run(120);
    EXPECT_EQ(std::lround(row[ch("fsw.mode")]), 2);
    EXPECT_EQ(row[sat_row_offset("fault_active")], 1.0);
    EXPECT_GT(row[ch("th.t_batt")] - row[sat_row_offset("temp_true") + 6], 50.0);
    sat_remove_fault(id);
    row = run(5);
    EXPECT_EQ(row[sat_row_offset("fault_active")], 0.0);
    EXPECT_LT(std::fabs(row[ch("th.t_batt")] - row[sat_row_offset("temp_true") + 6]), 2.0);

    // Halving the deployable array's efficiency halves its power (same instant, healthy twin).
    start();
    const std::vector<double> healthy = run(200);
    start();
    ASSERT_GT(sat_add_component_fault(0, 3, 0.5, 0.0, -1.0), 0);
    const std::vector<double> degraded = run(200);
    const int dep = sat_row_offset("panel_power") + 3;
    ASSERT_GT(healthy[dep], 1.0);
    EXPECT_NEAR(degraded[dep] / healthy[dep], 0.5, 0.02);
    sat_clear_faults();

    // The coating severity is a fraction: the free severity box of the page cannot push the absorptance of a face
    // above 1 or below 0 (5 acts as 1, -2 as no fault at all).
    const int face = 4;  // +Z
    const int label = sat_row_offset("fault_active");
    auto coated = [&](double severity) {
        start();
        EXPECT_GT(sat_add_component_fault(6, face, severity, 0.0, -1.0), 0);
        std::vector<double> row = run(300);
        row[label] = 0.0;  // compare the physics; the label is set by any registered fault
        return row;
    };
    const std::vector<double> full = coated(1.0);
    EXPECT_EQ(coated(5.0), full);
    start();
    const std::vector<double> clean = run(300);
    EXPECT_EQ(coated(-2.0), clean);
    const int tz = sat_row_offset("temp_true") + face;
    EXPECT_GT(full[tz], clean[tz] + 0.5);  // and the fully darkened face is warmer
    sat_clear_faults();

    // Channels written after the sensor-fault phase cannot be targets; neither can unknown kinds.
    EXPECT_EQ(sat_add_sensor_fault(channel("pl.state"), 0, 1.0, 0.0, -1.0), -1);
    EXPECT_EQ(sat_add_sensor_fault(channel("fsw.mode"), 0, 1.0, 0.0, -1.0), -1);
    EXPECT_EQ(sat_add_sensor_fault(channel("th.t_batt"), 9, 1.0, 0.0, -1.0), -1);
    EXPECT_EQ(sat_add_component_fault(99, 0, 1.0, 0.0, -1.0), -1);
}
