# Geçersiz arıza kaydı (T20): bu koşu BAŞLAMAMALI. `make run-fault` bunu dener.
#
# Hedef bir sensör kanalı değil (fsw.mode bir bayrak). FaultInjector kaydı reddeder; reddedilen kayıt sessizce
# atlansaydı kampanya arızalı sandığı bir koşunun yerine arızasız bir koşu alırdı. Bu yüzden S_define'daki
# FaultsSimObject.start simülasyonu başlangıçta, hata koduyla durdurur.
exec(open("RUN_nominal/input.py", encoding="utf-8").read())

fi.inj.specs[0].family = trick.FF_BIAS
fi.inj.specs[0].target = trick.CH_FSW_MODE
fi.inj.specs[0].t_onset = 1500.0
fi.inj.specs[0].t_end = 2100.0
fi.inj.specs[0].severity = 6.0
fi.inj.n_specs = 1
