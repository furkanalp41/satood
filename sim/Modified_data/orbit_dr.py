# Debug/V&V recording of the environment signals (not part of the ML dataset).
drg_orbit = trick.DRAscii("orbit")
drg_orbit.set_freq(trick.DR_Always)
drg_orbit.set_cycle(10.0)
for i in range(3):
    drg_orbit.add_variable(f"sig.env.r_eci[{i}]")
    drg_orbit.add_variable(f"sig.env.v_eci[{i}]")
    drg_orbit.add_variable(f"sig.env.sun_eci[{i}]")
    drg_orbit.add_variable(f"sig.env.b_eci[{i}]")
for name in ("eclipse", "beta", "solar_flux"):
    drg_orbit.add_variable(f"sig.env.{name}")
drg_orbit.add_variable("env.model.jd")
trick.add_data_record_group(drg_orbit, trick.DR_Buffer)
