# Debug/V&V recording of the ADCS truth state (not part of the ML dataset).
drg_adcs = trick.DRAscii("adcs")
drg_adcs.set_freq(trick.DR_Always)
drg_adcs.set_cycle(1.0)
for i in range(4):
    drg_adcs.add_variable(f"adcs.dyn.q_b_i[{i}]")
for i in range(3):
    drg_adcs.add_variable(f"adcs.dyn.w_b[{i}]")
    drg_adcs.add_variable(f"adcs.dyn.wheel_speed[{i}]")
    drg_adcs.add_variable(f"adcs.dyn.torque_ext[{i}]")
    drg_adcs.add_variable(f"adcs.dyn.h_inertial[{i}]")
drg_adcs.add_variable("sig.demand.power[1]", "adcs_power")
for i in range(3):
    drg_adcs.add_variable(f"adcs.sensors.gyro_bias[{i}]")
trick.add_data_record_group(drg_adcs, trick.DR_Buffer)
