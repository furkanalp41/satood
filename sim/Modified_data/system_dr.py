# Debug/V&V recording of the EPS, thermal, payload and mode-manager truth state (not part of the ML dataset).
drg_sys = trick.DRAscii("system")
drg_sys.set_freq(trick.DR_Always)
drg_sys.set_cycle(1.0)
for name in ("soc", "batt_current", "batt_voltage", "p_available", "p_extracted", "p_load", "p_mppt_loss",
             "p_batt_terminal", "p_batt_loss", "p_batt_stored", "load_shed", "soc_est"):
    drg_sys.add_variable(f"eps.model.{name}")
for i in range(4):
    drg_sys.add_variable(f"eps.model.panel_power[{i}]")
for i in range(5):
    drg_sys.add_variable(f"eps.model.load_power[{i}]")
    drg_sys.add_variable(f"sig.demand.power[{i}]")
for i in range(10):
    drg_sys.add_variable(f"thermal.model.temp[{i}]")
drg_sys.add_variable("thermal.model.heater_on")
for name in ("state", "tx_on", "buffer", "data_generated", "data_downlinked", "data_dropped", "detector_temp"):
    drg_sys.add_variable(f"payload.model.{name}")
for name in ("mode", "safe_entries", "safe_reason", "time_in_mode"):
    drg_sys.add_variable(f"fsw.mode.{name}")
for name in ("mode", "pointing", "payload_enable", "heater_on_temp"):
    drg_sys.add_variable(f"sig.cmd.{name}")
drg_sys.add_variable("sig.payload_req.imaging_window")
drg_sys.add_variable("sig.payload_req.time_to_imaging")
trick.add_data_record_group(drg_sys, trick.DR_Buffer)
