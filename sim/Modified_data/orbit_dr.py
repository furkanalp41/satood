# Debug/V&V recording of true orbit state (not part of the ML dataset).
drg_orbit = trick.DRAscii("orbit")
drg_orbit.set_freq(trick.DR_Always)
drg_orbit.set_cycle(10.0)
for i in range(3):
    drg_orbit.add_variable(f"env.orbit.r_eci[{i}]")
    drg_orbit.add_variable(f"env.orbit.v_eci[{i}]")
trick.add_data_record_group(drg_orbit, trick.DR_Buffer)
