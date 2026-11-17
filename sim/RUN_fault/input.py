# Arızalı deneme koşusu (T20): cd sim && ./S_main_*.exe RUN_fault/input.py     (kısaca: make run-fault)
#
# RUN_nominal ile aynı uydu, yörünge, tohum ve süre; üstüne RUN_fault/faults.json'daki sekiz arıza: altı sensör
# ailesinin her biri ve iki bileşen arızası, aralıkları üst üste binecek biçimde. Tek koşu enjektörün bütün
# yollarını çalıştırır; scripts/sim_fault_check.py bu koşuyu aynı arızalarla koşan Trick'siz zamanlayıcıyla
# (satood_run --fault ...) karşılaştırır: 50 kanal ve 5 etiket sütunu bit-aynı olmalıdır.
# Veri kümesi koşuları bunu kullanmaz; onları kampanya üreteci (T22) params.json'dan kurar, koşu başına tek arıza.
import json

exec(open("RUN_nominal/input.py", encoding="utf-8").read())

FAULT_SPECS = json.load(open("RUN_fault/faults.json", encoding="utf-8"))
exec(open("Modified_data/fault_specs.py", encoding="utf-8").read())
fi.inj.events_path = "RUN_fault/events.json"
