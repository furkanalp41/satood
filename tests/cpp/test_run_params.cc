// T22: params.json -> Spacecraft (tools/run_params.hh), its JSON reader (tools/json_min.hh) and the pre-roll
// (tools/preroll.hh). The Trick side of the same file is compared bit for bit by `make run-campaign`.
#include <cmath>
#include <cstdio>
#include <string>

#include <gtest/gtest.h>

#include "tools/preroll.hh"
#include "tools/run_params.hh"

using satood::ParamsMode;
using satood::RunParams;
using satood::json::Value;

namespace {

Value parsed(const std::string& text) {
    Value v;
    std::string error;
    EXPECT_TRUE(satood::json::parse(text, v, error)) << error << " in " << text;
    return v;
}

std::string parse_error(const std::string& text) {
    Value v;
    std::string error;
    EXPECT_FALSE(satood::json::parse(text, v, error)) << "accepted: " << text;
    return error;
}

std::string apply_error(const std::string& text, ParamsMode mode = ParamsMode::Run) {
    Spacecraft sc;
    RunParams run;
    std::string error;
    EXPECT_FALSE(satood::apply_run_params(parsed(text), mode, sc, run, error)) << "accepted: " << text;
    return error;
}

// A complete campaign file: every key the simulator reads, plus provenance keys it must ignore.
const char kFull[] = R"({
  "run_id": "run_00042", "campaign": {"name": "t", "hash": "abc"}, "beta_deg": 12.5, "schedule": "standard",
  "seed": 9007199254740993, "duration_s": 4500, "epoch_jd": 2461500.25, "ltan_hours": 9.75,
  "orbit": {"altitude_m": 550000.0, "inclination_deg": 97.6, "arg_lat0_deg": 123.456},
  "payload": {"imaging": [[100, 400], [5000.5, 5300]], "passes": [[2000, 2600]]},
  "initial": {"temp_k": [270, 271, 272, 273, 274, 275, 280, 281, 282, 283], "soc": 0.9125,
              "wheel_speed": [1.5, -2.5, 3.5], "q": [0.5, 0.5, 0.5, 0.5], "w": [0.001, -0.002, 0.003],
              "q_est": [0.5, 0.5, 0.5, -0.5], "gyro_bias_est": [1e-4, -2e-4, 3e-4]},
  "faults": [{"fault_id": 7, "family": "solar_degradation", "target": "panel_dep", "t_onset": 1500, "t_end": -1,
              "severity": 0.4, "profile": "ramp", "p": [600]}],
  "preroll": {"orbits": 2, "duration_s": 12000, "period_s": 5677, "imaging": [[700, 1000]], "passes": []}
})";

}  // namespace

// ---------------------------------------------------------------- JSON reader

TEST(JsonMin, ReadsEveryValueKind) {
    const Value v = parsed(R"( {"a": [1, -2.5e3, true, false, null, "x"], "b": {"c": {}}, "d": []} )");
    ASSERT_TRUE(v.is(Value::Object));
    const Value* a = v.find("a");
    ASSERT_NE(a, nullptr);
    ASSERT_EQ(a->items.size(), 6u);
    EXPECT_EQ(a->items[0].number, 1.0);
    EXPECT_EQ(a->items[1].number, -2500.0);
    EXPECT_TRUE(a->items[2].is(Value::Bool) && a->items[2].boolean);
    EXPECT_TRUE(a->items[3].is(Value::Bool) && !a->items[3].boolean);
    EXPECT_TRUE(a->items[4].is(Value::Null));
    EXPECT_EQ(a->items[5].text, "x");
    EXPECT_TRUE(v.find("b")->find("c")->is(Value::Object));
    EXPECT_TRUE(v.find("d")->is(Value::Array));
    EXPECT_EQ(v.find("missing"), nullptr);
    EXPECT_EQ(a->find("a"), nullptr);  // find on a non-object
}

TEST(JsonMin, NumbersRoundTripBitForBit) {
    // What the pre-roll writes ("%.17g") and what Python's json writes (shortest form) come back exactly.
    for (double x : {0.1, 1.0 / 3.0, 6.283185307179586, 2461406.5, 5676.9780285258585, -1e-300, 1.7976931348623157e308}) {
        char text[64];
        std::snprintf(text, sizeof text, "[%.17g]", x);
        EXPECT_EQ(parsed(text).items[0].number, x) << text;
    }
    EXPECT_EQ(parsed("[0.30000000000000004]").items[0].number, 0.1 + 0.2);
    EXPECT_EQ(parsed("9007199254740993").text, "9007199254740993");  // the source text survives above 2^53
}

TEST(JsonMin, DecodesEscapesAndUnicode) {
    EXPECT_EQ(parsed(R"("a\"b\\c\/d\n\t")").text, "a\"b\\c/d\n\t");
    EXPECT_EQ(parsed(R"("\u00fc\u011f")").text, "\xC3\xBC\xC4\x9F");      // ü ğ (Python writes them escaped)
    EXPECT_EQ(parsed(R"("\ud83d\ude80")").text, "\xF0\x9F\x9A\x80");      // surrogate pair
    EXPECT_EQ(parsed("\"\xC3\xBC\"").text, "\xC3\xBC");                    // raw UTF-8 passes through
}

TEST(JsonMin, RejectsMalformedDocuments) {
    for (const char* bad : {"", "{", "[1,]", "{\"a\":1,}", "{\"a\" 1}", "{a: 1}", "[1 2]", "01", "1.", "-", "1e",
                            "tru", "nul", "\"abc", "\"\\x\"", "\"\\u12\"", "\"\\ud83d\"", "[1] x", "{} {}",
                            "1e999", "NaN", "\"a\nb\""}) {
        EXPECT_FALSE(parse_error(bad).empty()) << bad;
    }
    // A key given twice would make "which value did the simulator use" depend on the reader.
    EXPECT_NE(parse_error(R"({"seed": 1, "seed": 2})").find("duplicate key"), std::string::npos);
    EXPECT_NE(parse_error(std::string(100, '[')).find("nesting"), std::string::npos);
    EXPECT_NE(parse_error("[1, x]").find("byte 4"), std::string::npos);  // says where
}

TEST(JsonMin, ParseFileReportsAMissingFile) {
    Value v;
    std::string error;
    EXPECT_FALSE(satood::json::parse_file("/nonexistent/params.json", v, error));
    EXPECT_NE(error.find("cannot read"), std::string::npos);
}

// ---------------------------------------------------------------- params -> Spacecraft

TEST(RunParams, EmptyFileLeavesTheDefaultRun) {
    Spacecraft sc, ref;
    RunParams run;
    std::string error;
    ASSERT_TRUE(satood::apply_run_params(parsed("{}"), ParamsMode::Run, sc, run, error)) << error;
    EXPECT_EQ(run.seed, 1ull);
    EXPECT_EQ(run.duration, 11400.0);
    EXPECT_EQ(sc.environment.epoch_jd, ref.environment.epoch_jd);
    EXPECT_EQ(sc.environment.ltan_hours, ref.environment.ltan_hours);
    EXPECT_EQ(sc.environment.orbit.arg_lat0, ref.environment.orbit.arg_lat0);
    EXPECT_EQ(sc.payload.imaging_count, ref.payload.imaging_count);  // default schedule kept
    EXPECT_EQ(sc.payload.pass_count, ref.payload.pass_count);
    EXPECT_EQ(sc.eps.p.soc0, ref.eps.p.soc0);
    EXPECT_EQ(sc.adcs_fsw.initialized, 0);
    EXPECT_EQ(sc.injector.n_specs, 0);
}

TEST(RunParams, EveryKeyReachesItsModel) {
    Spacecraft sc;
    RunParams run;
    std::string error;
    ASSERT_TRUE(satood::apply_run_params(parsed(kFull), ParamsMode::Run, sc, run, error)) << error;

    EXPECT_EQ(run.seed, 9007199254740993ull);  // exact above 2^53
    for (unsigned long long s : {sc.injector.seed, sc.adcs_sensors.seed, sc.eps.p.seed, sc.thermal.p.seed,
                                 sc.payload.seed})
        EXPECT_EQ(s, 9007199254740993ull);  // one root seed for every stochastic model
    EXPECT_EQ(run.duration, 4500.0);
    EXPECT_EQ(sc.environment.epoch_jd, 2461500.25);
    EXPECT_EQ(sc.environment.ltan_hours, 9.75);
    EXPECT_EQ(sc.environment.orbit.altitude, 550000.0);
    // The exact expression of the Trick input file (campaign_params.py): deg * pi / 180, left to right.
    EXPECT_EQ(sc.environment.orbit.inclination, 97.6 * satood::kPi / 180.0);
    EXPECT_EQ(sc.environment.orbit.arg_lat0, 123.456 * satood::kPi / 180.0);
    EXPECT_EQ(run.arg_lat0, sc.environment.orbit.arg_lat0);

    ASSERT_EQ(sc.payload.imaging_count, 2);
    EXPECT_EQ(sc.payload.imaging_start[1], 5000.5);
    EXPECT_EQ(sc.payload.imaging_end[1], 5300.0);
    ASSERT_EQ(sc.payload.pass_count, 1);
    EXPECT_EQ(sc.payload.pass_start[0], 2000.0);
    EXPECT_EQ(sc.payload.pass_end[0], 2600.0);

    EXPECT_EQ(sc.thermal.p.temp0[0], 270.0);
    EXPECT_EQ(sc.thermal.p.temp0[TH_NODE_COUNT - 1], 283.0);
    EXPECT_EQ(sc.eps.p.soc0, 0.9125);
    EXPECT_EQ(sc.adcs_dyn.wheel_speed0[1], -2.5);
    EXPECT_EQ(sc.adcs_dyn.q0[3], 0.5);
    EXPECT_EQ(sc.adcs_dyn.w0[2], 0.003);
    EXPECT_EQ(sc.adcs_fsw.initialized, 1);
    EXPECT_EQ(sc.adcs_fsw.q_est[3], -0.5);
    EXPECT_EQ(sc.adcs_fsw.bias_est[1], -2e-4);

    ASSERT_EQ(sc.injector.n_specs, 1);
    const FaultSpec& f = sc.injector.specs[0];
    EXPECT_EQ(f.id, 7);  // the file's fault_id, not the position in the list
    EXPECT_EQ(f.family, FF_SOLAR_DEGRADATION);
    EXPECT_EQ(f.target, CT_PANEL_DEP);
    EXPECT_EQ(f.t_onset, 1500.0);
    EXPECT_EQ(f.t_end, -1.0);
    EXPECT_EQ(f.severity, 0.4);
    EXPECT_EQ(f.profile, FP_RAMP);
    EXPECT_EQ(f.p[0], 600.0);
    sc.init();
    EXPECT_EQ(sc.injector.n_rejected, 0);
    // The initial state is the state at t = 0.
    EXPECT_EQ(sc.thermal.temp[6], 280.0);
    EXPECT_EQ(sc.eps.soc, 0.9125);
    EXPECT_EQ(sc.adcs_dyn.wheel_speed[2], 3.5);
}

TEST(RunParams, APayloadSectionReplacesTheDefaultSchedule) {
    Spacecraft sc;
    RunParams run;
    std::string error;
    ASSERT_TRUE(satood::apply_run_params(parsed(R"({"payload": {"passes": [[10, 20]]}})"), ParamsMode::Run, sc, run,
                                         error));
    EXPECT_EQ(sc.payload.imaging_count, 0);  // not the two default windows
    EXPECT_EQ(sc.payload.pass_count, 1);
    ASSERT_TRUE(satood::apply_run_params(parsed(R"({"payload": {}})"), ParamsMode::Run, sc, run, error));
    EXPECT_EQ(sc.payload.pass_count, 0);
}

TEST(RunParams, AMisspeltOrMalformedParameterIsAnError) {
    EXPECT_NE(apply_error(R"({"orbit": {"altitude": 5e5}})").find("orbit.altitude"), std::string::npos);
    EXPECT_NE(apply_error(R"({"initial": {"soc0": 0.9}})").find("initial.soc0"), std::string::npos);
    EXPECT_NE(apply_error(R"({"payload": {"imagng": []}})").find("payload.imagng"), std::string::npos);
    EXPECT_NE(apply_error(R"({"payload": {"imaging": [[5, 5]]}})").find("end must be after start"),
              std::string::npos);
    EXPECT_NE(apply_error(R"({"initial": {"temp_k": [1, 2, 3]}})").find("list of 10"), std::string::npos);
    EXPECT_NE(apply_error(R"({"initial": {"q_est": [1, 0, 0, 0]}})").find("come together"), std::string::npos);
    EXPECT_NE(apply_error(R"({"seed": -1})").find("seed"), std::string::npos);
    EXPECT_NE(apply_error(R"({"seed": 1.5})").find("seed"), std::string::npos);
    EXPECT_NE(apply_error(R"({"duration_s": 0})").find("duration_s"), std::string::npos);
    EXPECT_NE(apply_error(R"({"duration_s": 10.5})").find("duration_s"), std::string::npos);
    EXPECT_NE(apply_error(R"({"ltan_hours": "10.5"})").find("ltan_hours"), std::string::npos);
    EXPECT_NE(apply_error(R"({"faults": {}})").find("faults must be a list"), std::string::npos);
    EXPECT_NE(apply_error("[]").find("object"), std::string::npos);
    std::string many = R"({"payload": {"imaging": [)";
    for (int k = 0; k <= PAYLOAD_MAX_WINDOWS; ++k)
        many += (k ? ", [" : "[") + std::to_string(10 * k) + ", " + std::to_string(10 * k + 5) + "]";
    EXPECT_NE(apply_error(many + "]}}").find("at most"), std::string::npos);
}

TEST(RunParams, AFaultEntryMustBeCompleteAndKnown) {
    const std::string ok = R"("fault_id": 0, "family": "bias", "target": "adcs.gyro_x", "t_onset": 1500)";
    Spacecraft sc;
    RunParams run;
    std::string error;
    ASSERT_TRUE(satood::apply_run_params(parsed("{\"faults\": [{" + ok + "}]}"), ParamsMode::Run, sc, run, error));
    EXPECT_EQ(sc.injector.specs[0].t_end, -1.0);  // defaults: until the end, severity 0, step
    EXPECT_EQ(sc.injector.specs[0].target, CH_ADCS_GYRO_X);

    auto bad = [](const std::string& entry) { return apply_error("{\"faults\": [{" + entry + "}]}"); };
    EXPECT_NE(bad(R"("family": "bias", "target": "adcs.gyro_x", "t_onset": 1)").find("missing key fault_id"),
              std::string::npos);
    EXPECT_NE(bad(ok + R"(, "sevrity": 3)").find("faults[0].sevrity"), std::string::npos);
    EXPECT_NE(bad(R"("fault_id": 40000, "family": "bias", "target": "adcs.gyro_x", "t_onset": 1)").find("32767"),
              std::string::npos);
    EXPECT_NE(bad(R"("fault_id": 0, "family": "gremlins", "target": "adcs.gyro_x", "t_onset": 1)")
                  .find("unknown family"),
              std::string::npos);
    // A component name is not a target of a sensor family, and the other way round.
    EXPECT_NE(bad(R"("fault_id": 0, "family": "bias", "target": "rw1", "t_onset": 1)").find("unknown target"),
              std::string::npos);
    EXPECT_NE(bad(R"("fault_id": 0, "family": "rw_friction", "target": "adcs.gyro_x", "t_onset": 1)")
                  .find("unknown target"),
              std::string::npos);
    EXPECT_NE(bad(ok + R"(, "profile": "sawtooth")").find("profile"), std::string::npos);
    EXPECT_NE(bad(ok + R"(, "p": [1, 2, 3, 4, 5])").find("at most 4"), std::string::npos);
    EXPECT_NE(bad(R"("fault_id": 0, "family": 1, "target": "adcs.gyro_x", "t_onset": 1)").find("names"),
              std::string::npos);

    std::string nine = "{\"faults\": [";
    for (int k = 0; k <= FAULT_MAX_SPECS; ++k)
        nine += std::string(k ? ", " : "") + "{\"fault_id\": " + std::to_string(k) +
                R"(, "family": "bias", "target": "adcs.gyro_x", "t_onset": 1500})";
    EXPECT_NE(apply_error(nine + "]}").find("faults per run"), std::string::npos);
}

TEST(RunParams, PrerollModeIsTheFaultFreeRunBeforeTheCampaignRun) {
    Spacecraft sc, ref;
    RunParams run;
    std::string error;
    ASSERT_TRUE(satood::apply_run_params(parsed(kFull), ParamsMode::Preroll, sc, run, error)) << error;
    EXPECT_EQ(run.duration, 12000.0);                 // the pre-roll's own length, not duration_s
    EXPECT_EQ(run.preroll_period, 5677.0);
    EXPECT_EQ(run.seed, 9007199254740993ull);         // the same spacecraft: same constant sensor errors
    EXPECT_EQ(run.arg_lat0, 123.456 * satood::kPi / 180.0);
    EXPECT_EQ(sc.environment.epoch_jd, 2461500.25 - 12000.0 / 86400.0);  // ends at the campaign epoch
    EXPECT_EQ(sc.environment.ltan_hours, 9.75);
    ASSERT_EQ(sc.payload.imaging_count, 1);           // the pre-roll's schedule, not the run's
    EXPECT_EQ(sc.payload.imaging_start[0], 700.0);
    EXPECT_EQ(sc.payload.pass_count, 0);
    EXPECT_EQ(sc.injector.n_specs, 0);                // no faults
    EXPECT_EQ(sc.eps.p.soc0, ref.eps.p.soc0);         // cold start: `initial` is what the pre-roll produces
    EXPECT_EQ(sc.thermal.p.temp0[0], ref.thermal.p.temp0[0]);
    EXPECT_EQ(sc.adcs_fsw.initialized, 0);

    EXPECT_NE(apply_error(R"({"seed": 1})", ParamsMode::Preroll).find("preroll section is missing"),
              std::string::npos);
    EXPECT_NE(apply_error(R"({"preroll": {"duration_s": 100}})", ParamsMode::Preroll).find("period_s"),
              std::string::npos);
    EXPECT_NE(apply_error(R"({"preroll": {"duration_s": 100, "period_s": 10, "seed": 3}})", ParamsMode::Preroll)
                  .find("preroll.seed"),
              std::string::npos);
}

// ---------------------------------------------------------------- pre-roll

TEST(Preroll, ArgumentOfLatitudeAndNodeOfAFreshOrbit) {
    for (double u : {0.0, 0.7, 2.5, 4.0, 6.0}) {
        Orbit orbit;
        orbit.raan = 1.1;
        orbit.arg_lat0 = u;
        orbit.init();
        EXPECT_NEAR(satood::wrap_pi(satood::argument_of_latitude(orbit.r_eci, orbit.v_eci) - u), 0.0, 1e-12);
        EXPECT_NEAR(satood::node_right_ascension(orbit.r_eci, orbit.v_eci), 1.1, 1e-12);
    }
    EXPECT_NEAR(satood::wrap_pi(3.0 * satood::kPi + 0.25), -satood::kPi + 0.25, 1e-12);
}

TEST(Preroll, EndsAtTheOrbitPhaseWhereTheRunStarts) {
    // With J2 the phase after N orbits is not start + n * t: for a 15-orbit pre-roll the two-body guess misses
    // by degrees, and by how much depends on the start. The solver must land on the target for every phase.
    Environment env;
    double worst_guess = 0.0;
    for (double target : {0.3, 1.9, 3.3, 5.1}) {
        for (double duration : {11354.0, 85155.0}) {
            double miss = 1.0;
            const double start = satood::preroll_arg_lat0(env, target, duration, &miss);
            EXPECT_LT(std::fabs(miss), 1e-10);
            Environment e = env;
            EnvironmentOut out;
            e.orbit.arg_lat0 = start;
            e.init(out);
            for (long k = 0; k < std::lround(duration); ++k) e.step(1.0, out);
            EXPECT_NEAR(satood::wrap_pi(satood::argument_of_latitude(out.r_eci, out.v_eci) - target), 0.0, 1e-9);
            // What a two-body back-propagation alone would have given.
            const double a = satood::kREarth + env.orbit.altitude;
            const double guess = target - std::sqrt(satood::kMuEarth / (a * a * a)) * duration;
            worst_guess = std::max(worst_guess, std::fabs(satood::wrap_pi(start - guess)));
        }
    }
    EXPECT_GT(worst_guess, 0.01);  // the correction is real (> 0.5 deg), not a formality
}

TEST(Preroll, FinalStateIsWrittenAndTheCampaignRunStartsFromIt) {
    // Two-orbit pre-roll (too short to settle; this checks the hand-over, not the equilibrium). It starts and
    // ends near the orbit noon of the default 10:30 orbit (argument of latitude ~333 deg), as the planner's
    // pre-rolls do: a cold start in eclipse has no attitude solution and would enter SAFE.
    const std::string text = R"({"seed": 5, "duration_s": 600, "ltan_hours": 10.5,
        "orbit": {"arg_lat0_deg": 340.0},
        "payload": {"imaging": [], "passes": []},
        "preroll": {"duration_s": 11354, "period_s": 5677, "imaging": [[5000, 5300]], "passes": [[2500, 3100]]}})";
    const std::string path = ::testing::TempDir() + "satood_preroll_state.json";
    ASSERT_EQ(satood::run_preroll(parsed(text), path), 0);
    Value state;
    std::string error;
    ASSERT_TRUE(satood::json::parse_file(path, state, error)) << error;
    const Value* initial = state.find("initial");
    const Value* check = state.find("diagnostics");
    ASSERT_NE(initial, nullptr);
    ASSERT_NE(check, nullptr);
    EXPECT_EQ(check->find("duration_s")->number, 11354.0);
    EXPECT_LT(std::fabs(check->find("arg_lat_error_deg")->number), 1e-6);
    EXPECT_LT(std::fabs(check->find("raan_error_deg")->number), 0.1);  // J2 node drift vs. the Sun over 3 h
    EXPECT_EQ(check->find("safe_entries")->number, 0.0);
    EXPECT_GT(check->find("residual_k")->number, 1.0);  // two orbits from 20 degC: far from periodic

    // The campaign run with that initial state starts exactly there.
    Value params = parsed(text);
    params.members.emplace_back("initial", *initial);
    Spacecraft sc;
    RunParams run;
    ASSERT_TRUE(satood::apply_run_params(params, ParamsMode::Run, sc, run, error)) << error;
    sc.init();
    for (int i = 0; i < TH_NODE_COUNT; ++i)
        EXPECT_EQ(sc.thermal.temp[i], initial->find("temp_k")->items[static_cast<size_t>(i)].number);
    EXPECT_LT(sc.thermal.temp[TH_BATT], 293.0);  // cooled from the 20 degC default
    EXPECT_EQ(sc.eps.soc, initial->find("soc")->number);
    EXPECT_GT(sc.eps.soc, 0.85);                 // charged up from the 0.80 default
    for (int i = 0; i < 4; ++i) EXPECT_EQ(sc.adcs_dyn.q_b_i[i], initial->find("q")->items[static_cast<size_t>(i)].number);
    // Warm start: the estimator has an attitude solution in the first frame and points where it pointed.
    EXPECT_EQ(sc.adcs_fsw.initialized, 1);
    EXPECT_LT(sc.adcs_fsw.att_err, 0.1);
    sc.run_until(600.0);
    EXPECT_EQ(sc.mode_manager.safe_entries, 0);
    std::remove(path.c_str());

    // A pre-roll shorter than two orbits cannot measure its own periodicity: refused.
    EXPECT_EQ(satood::run_preroll(parsed(R"({"preroll": {"duration_s": 6000, "period_s": 5677}})"), path), 2);
}

TEST(Preroll, ARunThatStartsInEclipseNeedsTheEstimatorState) {
    // Mid-eclipse start (argument of latitude opposite the orbit noon of the default 10:30 orbit, ~333 deg).
    const std::string text = R"({"seed": 3, "duration_s": 900, "orbit": {"arg_lat0_deg": 153.0},
        "payload": {"imaging": [], "passes": []},
        "preroll": {"duration_s": 14192, "period_s": 5677, "imaging": [], "passes": []}})";
    const std::string path = ::testing::TempDir() + "satood_preroll_eclipse.json";
    ASSERT_EQ(satood::run_preroll(parsed(text), path), 0);
    Value state;
    std::string error;
    ASSERT_TRUE(satood::json::parse_file(path, state, error)) << error;
    std::remove(path.c_str());

    auto run_with = [&](bool estimator) {
        Value initial = *state.find("initial");
        if (!estimator) {
            std::vector<std::pair<std::string, Value>> kept;
            for (const auto& m : initial.members)
                if (m.first != "q_est" && m.first != "gyro_bias_est") kept.push_back(m);
            initial.members = kept;
        }
        Value params = parsed(text);
        params.members.emplace_back("initial", initial);
        Spacecraft sc;
        RunParams run;
        EXPECT_TRUE(satood::apply_run_params(params, ParamsMode::Run, sc, run, error)) << error;
        sc.init();
        EXPECT_EQ(sc.env.eclipse, 1.0);  // the premise: no Sun at t = 0
        sc.run_until(900.0);
        return sc.mode_manager.safe_entries;
    };
    EXPECT_EQ(run_with(true), 0);
    // Without it there is no attitude solution until sunrise (TRIAD needs the Sun): att_err = pi for longer than
    // the 300 s persistence of the onboard pointing limit, and a fault-free run enters SAFE.
    EXPECT_EQ(run_with(false), 1);
}
