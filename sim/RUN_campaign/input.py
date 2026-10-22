# Kampanya koşusu giriş dosyası (ADR-003). Koşucu SATOOD_PARAMS ortam değişkenine params.json yolunu verir.
# Tam şema ve uygulama: T22 (python/satood/campaign). Bu iskelet yalnız yörünge parametrelerini uygular.
import json
import math
import os

params = json.load(open(os.environ["SATOOD_PARAMS"], encoding="utf-8"))

exec(open("Modified_data/telemetry_dr.py", encoding="utf-8").read())
trick.exec_set_software_frame(0.1)
trick.real_time_disable()

orb = params.get("orbit", {})
env.orbit.altitude = float(orb.get("altitude_m", 500.0e3))
env.orbit.inclination = math.radians(float(orb.get("inclination_deg", 97.4)))
env.orbit.raan = math.radians(float(orb.get("raan_deg", 0.0)))

trick.stop(float(params.get("duration_s", 11400.0)))
