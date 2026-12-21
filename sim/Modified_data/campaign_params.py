# params.json -> Trick değişkenleri (T22): kampanya koşusunun tek parametre yolunun Trick tarafı.
# Girdi dosyasında, `params` sözlüğü tanımlandıktan sonra:
#
#     exec(open("Modified_data/campaign_params.py", encoding="utf-8").read())
#
# Aynı dosyayı Trick'siz zamanlayıcıya tests/cpp/tools/run_params.hh uygular. İKİSİ BİRLİKTE DEĞİŞİR: burada
# okunan her anahtar orada da okunmalı, birim dönüşümü aynı sırayla yazılmalı (`make run-campaign` iki koşuyu
# bit düzeyinde karşılaştırır). Anahtarlar ve birimler: docs/notes/CAMPAIGN.md.
# Bölümlerin içinde bilinmeyen anahtar hatadır (yanlış yazılmış bir parametre sessizce yok sayılmasın).
import math


def _section(name, allowed):
    section = params.get(name)
    if section is None:
        return None
    if not isinstance(section, dict):
        raise ValueError("params: %s bir nesne olmalı" % name)
    unknown = sorted(set(section) - set(allowed))
    if unknown:
        raise ValueError("params: bilinmeyen anahtar %s.%s" % (name, unknown[0]))
    return section


def _fill(array, values, n, where):
    if not isinstance(values, list) or len(values) != n:
        raise ValueError("params: %s %d sayılık bir liste olmalı" % (where, n))
    for _k, _v in enumerate(values):
        array[_k] = float(_v)


def _windows(values, start, end, where):
    if len(values) > 64:  # PAYLOAD_MAX_WINDOWS
        raise ValueError("params: %s: en çok 64 pencere" % where)
    for _k, (_s, _e) in enumerate(values):
        if not float(_e) > float(_s):
            raise ValueError("params: %s[%d]: bitiş başlangıçtan sonra olmalı" % (where, _k))
        start[_k] = float(_s)
        end[_k] = float(_e)
    return len(values)


# Tek kök tohum: her model kendi akışını ondan türetir (ARCHITECTURE 4.5; Spacecraft::set_seed ile aynı liste).
_seed = int(params.get("seed", 1))
fi.inj.seed = _seed
adcs.sensors.seed = _seed
eps.model.p.seed = _seed
thermal.model.p.seed = _seed
payload.model.seed = _seed

if "epoch_jd" in params:
    env.model.epoch_jd = float(params["epoch_jd"])
if "ltan_hours" in params:
    env.model.ltan_hours = float(params["ltan_hours"])

_orbit = _section("orbit", ["altitude_m", "inclination_deg", "arg_lat0_deg"])
if _orbit is not None:
    if "altitude_m" in _orbit:
        env.model.orbit.altitude = float(_orbit["altitude_m"])
    # Derece -> radyan: deg * pi / 180, soldan sağa (run_params.hh ile aynı ifade).
    if "inclination_deg" in _orbit:
        env.model.orbit.inclination = float(_orbit["inclination_deg"]) * math.pi / 180.0
    if "arg_lat0_deg" in _orbit:
        env.model.orbit.arg_lat0 = float(_orbit["arg_lat0_deg"]) * math.pi / 180.0

_payload = _section("payload", ["imaging", "passes"])
if _payload is not None:  # kampanya koşusunun pencereleri tam olarak dosyadakilerdir
    payload.model.imaging_count = _windows(_payload.get("imaging", []), payload.model.imaging_start,
                                           payload.model.imaging_end, "payload.imaging")
    payload.model.pass_count = _windows(_payload.get("passes", []), payload.model.pass_start,
                                        payload.model.pass_end, "payload.passes")

_initial = _section("initial", ["temp_k", "soc", "wheel_speed", "q", "w", "q_est", "gyro_bias_est"])
if _initial is not None:
    if "temp_k" in _initial:
        _fill(thermal.model.p.temp0, _initial["temp_k"], 10, "initial.temp_k")
    if "soc" in _initial:
        eps.model.p.soc0 = float(_initial["soc"])
    if "wheel_speed" in _initial:
        _fill(adcs.dyn.wheel_speed0, _initial["wheel_speed"], 3, "initial.wheel_speed")
    if "q" in _initial:
        _fill(adcs.dyn.q0, _initial["q"], 4, "initial.q")
    if "w" in _initial:
        _fill(adcs.dyn.w0, _initial["w"], 3, "initial.w")
    # Uçuş yazılımı kestiricisi: yoksa tutulmada başlayan koşu güneş doğana kadar yönelim çözemez (SAFE).
    if "q_est" in _initial or "gyro_bias_est" in _initial:
        if not ("q_est" in _initial and "gyro_bias_est" in _initial):
            raise ValueError("params: initial.q_est ve initial.gyro_bias_est birlikte verilir")
        _fill(adcs.fsw.q_est, _initial["q_est"], 4, "initial.q_est")
        _fill(adcs.fsw.bias_est, _initial["gyro_bias_est"], 3, "initial.gyro_bias_est")
        adcs.fsw.initialized = 1

FAULT_SPECS = params.get("faults", [])
for _f in FAULT_SPECS:
    _unknown = sorted(set(_f) - {"fault_id", "family", "target", "t_onset", "t_end", "severity", "profile", "p"})
    if _unknown or "fault_id" not in _f:
        raise ValueError("params: faults öğesinde bilinmeyen anahtar %s ya da eksik fault_id" % _unknown)
exec(open("Modified_data/fault_specs.py", encoding="utf-8").read())

_duration = float(params.get("duration_s", 11400.0))
if not (_duration > 0.0 and _duration == math.floor(_duration)):
    raise ValueError("params: duration_s pozitif tam saniye olmalı")
trick.stop(_duration)
