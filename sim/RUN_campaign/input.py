# Kampanya koşusu (ADR-003, T22). Koşucu (python/satood/campaign/runner.py) iki ortam değişkeni verir:
#   SATOOD_PARAMS  koşunun params.json'ı (tohum, yörünge, takvim, başlangıç durumu, arıza)
#   SATOOD_OUT     olay listesinin yazılacağı dizin (Trick'in -O seçeneğiyle aynı: veri kaydı da oraya gider)
# Elle: cd sim && SATOOD_PARAMS=/yol/params.json SATOOD_OUT=/yol ./S_main_*.exe RUN_campaign/input.py -O /yol
import json
import os

params = json.load(open(os.environ["SATOOD_PARAMS"], encoding="utf-8"))

exec(open("Modified_data/telemetry_dr.py", encoding="utf-8").read())
trick.exec_set_software_frame(0.1)
trick.real_time_disable()

exec(open("Modified_data/campaign_params.py", encoding="utf-8").read())
fi.inj.events_path = os.path.join(os.environ.get("SATOOD_OUT", "RUN_campaign"), "events.json")
