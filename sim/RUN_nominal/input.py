# Elle deneme koşusu: cd sim && ./S_main_*.exe RUN_nominal/input.py
exec(open("Modified_data/telemetry_dr.py", encoding="utf-8").read())
exec(open("Modified_data/orbit_dr.py", encoding="utf-8").read())

trick.exec_set_software_frame(0.1)
trick.real_time_disable()

env.orbit.altitude = 500.0e3
env.orbit.inclination = 97.4 * 3.141592653589793 / 180.0
env.orbit.raan = 0.0
env.orbit.use_j2 = 1

trick.stop(11400.0)
