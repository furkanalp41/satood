# Elle deneme koşusu: cd sim && ./S_main_*.exe RUN_nominal/input.py
exec(open("Modified_data/telemetry_dr.py", encoding="utf-8").read())
exec(open("Modified_data/orbit_dr.py", encoding="utf-8").read())
exec(open("Modified_data/adcs_dr.py", encoding="utf-8").read())
exec(open("Modified_data/system_dr.py", encoding="utf-8").read())

trick.exec_set_software_frame(0.1)
trick.real_time_disable()

env.model.orbit.altitude = 500.0e3
env.model.orbit.inclination = 97.4 * 3.141592653589793 / 180.0
env.model.orbit.use_j2 = 1
env.model.epoch_jd = env.model.calendar_to_jd(2027, 1, 1, 0, 0, 0.0)
env.model.ltan_hours = 10.5   # RAAN epoch'taki güneşten türetilir (beta ~ 20 derece, tutulmalı yörünge)

trick.stop(11400.0)

# Başlangıç: dingin (w0 = 0), varsayılan yönelim; FSW ilk dakikada güneşe yönelir (SIM-04).
# Bu dosyadaki değerler modellerin varsayılanlarıdır: Trick'siz referans koşu (Spacecraft, satood_run) aynı
# varsayılanlarla çalışır ve duman testi iki telemetriyi karşılaştırır. Burada bir parametre değişirse
# tests/cpp/tools/satood_run.cc de değişmelidir.
adcs.dyn.w0 = [0.0, 0.0, 0.0]
