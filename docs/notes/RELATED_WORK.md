# İlgili çalışmalar notu (T03)

BibTeX: [`paper/refs.bib`](../../paper/refs.bib) — 27 kayıt, 6 eksen (3'ü 2026-11-10 T64 hedefli aramasıyla eklendi). Her kayıt birincil kaynaktan doğrulandı
(DOI içerik müzakeresi `curl -LH "Accept: application/x-bibtex" https://doi.org/<DOI>`, Crossref API,
arXiv API; ICLR kayıtları için arXiv PDF başlığındaki "Published as a conference paper at ICLR" ibaresi).
Erişim tarihi: 2026-10-22.

**Okuma derinliği:** Kartlar çoğunlukla abstract'a, bazıları tam metnin değerlendirme/OOD bölümlerine
dayanır (her kartta "Kaynak" satırı). "Belirlenemedi" = okunan metinde yok; bildiride iddia olarak
kullanmadan önce tam metin okunmalı.

| Eksen | Kayıtlar |
|---|---|
| A. Uzay aracı telemetrisinde AD | hundman2018detecting, kotowski2024european, ruszczak2025opssat, nguyen2026toward |
| B. TSAD değerlendirme eleştirileri | kim2022towards, wu2021current, garg2022evaluation, paparrizos2022tsbuad, paparrizos2022volume |
| C. Derin AE / Transformer AD | malhotra2016lstm, su2019robust, audibert2020usad, tuli2022tranad, xu2022anomaly |
| D. Klasik yöntemler | liu2008isolation, scholkopf2001estimating, chen2016xgboost |
| E. OOD / açık-küme tanıma | hendrycks2017baseline, geng2021recent, yang2024generalized, ruff2020deep, neupane2024comparative |
| F. Uzay FDIR + sentetik/simülasyon veri | wander2013innovative, kurtoglu2009systematic, saraygordafshari2024enhanced, xia2027alternating, nasa2026trick |

**En önemli 5 kaynak** (★, bildirinin konumlandırmasını taşıyanlar): ruff2020deep, ruszczak2025opssat,
hundman2018detecting, kim2022towards, garg2022evaluation. Bunlarda `Büşra notu:` satırı Büşra'nın kendi
yorumudur.

---

## A. Uzay aracı telemetrisinde anomali tespiti

### ★ [hundman2018detecting] LSTM + parametrik olmayan dinamik eşik (2018, KDD)
- Problem / veri: Gerçek uzay aracı telemetrisi; SMAP uydusu ve MSL (Curiosity) gezgininin uzman etiketli anomalileri (ISA raporları).
- Yöntem: Kanal başına LSTM tahmincisi; düzleştirilmiş tahmin hatası üzerinde denetimsiz, parametrik olmayan dinamik eşik; yanlış pozitifleri azaltan budama.
- Değerlendirme: P/R/F0.5 (budamalı toplam F0.5 = 0.71), olay düzeyinde: tahmin dizisi etiketli diziyle herhangi bir örtüşmede 1 TP. Noktasal point-adjust açıkça anılmıyor; "herhangi örtüşme" kuralı olay düzeyinde benzer bir gevşeklik.
- Genelleme/OOD: Görülmemiş arıza türüne genelleme deneyi yok (yöntem zaten arıza etiketiyle eğitilmiyor).
- SatOOD için önemi: Kanonik baz çizgi (Telemanom); tahmin/yeniden kurma hatası + eşik yaklaşımının atası; SMAP/MSL'nin kaynağı.
- Kaynak: arXiv 1802.04431 tam metin.
- Büşra notu: Gerçek uydu verisi gerçek koşulları yansıtır ancak arıza örnekleri az ve kontrol edilmesi zordur; simülatör verisi ise farklı arıza türlerini ve şiddetlerini kontrollü biçimde üretmeyi sağlar ancak gerçek dünyayı tam yansıtmayabilir.

### [kotowski2024european] ESA Anomaly Detection Benchmark — ESA-ADB (2024, arXiv)
- Problem / veri: Gerçek çok değişkenli uydu telemetrisi için anlaşılır benchmark eksikliği. Üç ESA görevinden gerçek telemetri (ikisi ESA-ADB'de); etiketler: anomali, "rare nominal event", iletişim boşluğu; anomaliler Blázquez-García taksonomisiyle tiplendirilmiş.
- Yöntem: Benchmark; hiyerarşik değerlendirme hattı; Telemanom-ESA, DC-VAE-ESA, Windowed iForest, GlobalSTD vb. uyarlanmış.
- Değerlendirme: Düzeltilmiş olay-bazlı F0.5, kanal/alt-sistem farkında F0.5, affiliation F0.5, olay-bazlı alarm precision ve zamanlama metriği ADTQC. Point-adjust geçmiyor.
- Genelleme/OOD: Görülmemiş anomali sınıfına genelleme protokolü yok; bölmeler zamansal / görev evresine göre.
- SatOOD için önemi: Metrik protokolümüz için en güncel uzay referansı (olay bazlı + zamanlama). Gerçek veride arıza zorluğunun kontrol edilemediğini gösterir.
- Kaynak: arXiv 2406.17826v2 tam metin taraması.

### ★ [ruszczak2025opssat] OPS-SAT anomali benchmark'ı — OPSSAT-AD (2025, Scientific Data)
- Problem / veri: Etiketli gerçek uydu telemetrisi eksikliği; ESA OPS-SAT CubeSat telemetrisi, segment bazlı. Sabit bölme: 1494 eğitim / 529 test segmenti.
- Yöntem: 30 denetimli ve denetimsiz, klasik ve derin baz çizgi (FCNN, XGBOD, RF+ICCS vb.).
- Değerlendirme: Accuracy, P, R, F1, MCC, AUC-ROC, AUC-PR; segment düzeyinde ikili sınıflandırma. Point-adjust yok.
- Genelleme/OOD: Ele alınmıyor; tek sabit bölme. Bu bölmede en iyi skorlar denetimli yöntemlerde (FCNN F1 = 0.946).
- SatOOD için önemi: "Denetimli > denetimsiz" bulgusunun **dağılım-içi** bir bölmede elde edildiğinin güncel örneği; SatOOD'un sorduğu aile-dışı soruyu açık bırakır.
- Kaynak: arXiv 2407.04730v1 tam metin.
- Büşra notu: Tam olarak güvenmezdim; çünkü model testte yalnızca eğitimde gördüğü arıza türlerinde başarılı olmuş, daha önce karşılaşmadığı arızaları tespit edebileceği henüz kanıtlanmamıştır.

### [nguyen2026toward] ESA-ADB üzerinde denetimli/denetimsiz kıyas (2026, arXiv)
- Problem / veri: Büyük ölçekli gerçek uydu telemetrisi (ESA-ADB, iki görev, farklı zaman ölçekleri); konuşlandırılabilirlik.
- Yöntem: Denetimli Multiscale CNN, GCN, GAT; denetimsiz Elliptic Envelope ve ECOD.
- Değerlendirme: Belirlenemedi (abstract); bölmenin zamansal mı olduğu ve anomali tipinin eğitim/test arasında ayrılıp ayrılmadığı abstract'ta yok.
- Genelleme/OOD: Abstract'ta görülmemiş anomali tipi deneyi yok. Bulgular: denetimli modeller genel olarak daha güçlü, denetimsizler kesinlikte rekabetçi ve hesapça çok ucuz.
- SatOOD için önemi: "Denetimli > denetimsiz" bulgusunun ESA-ADB'de de tekrarlandığı en güncel örnek; aile-dışı soruyu açık bırakıyor. Bildiride kullanmadan önce bölme kurgusu tam metinden teyit edilmeli.
- Kaynak: arXiv 2607.07335 abstract (2026-11-10, T64 hedefli araması).

## B. Zaman serisi AD değerlendirme eleştirileri

### ★ [kim2022towards] Zaman serisi AD'nin titiz değerlendirmesi (2022, AAAI)
- Problem / veri: Benchmark TSAD veri kümelerinde yüksek F1 raporları; çoğu puanlamadan önce point-adjust (PA) uyguluyor.
- Yöntem: PA'nın başarımı abartmasını teorik ve deneysel olarak gösterme; yeni baz çizgi ve değerlendirme protokolü önerisi.
- Değerlendirme: PA ile rastgele bir skor bile SOTA görünebiliyor ve sıralamalar yanıltıcı oluyor; PA olmadan eğitilmemiş bir model mevcut yöntemlerle karşılaştırılabilir.
- Genelleme/OOD: Ele alınmıyor (abstract).
- SatOOD için önemi: Protokolümüzdeki "point-adjust kullanılmaz" kuralının birincil gerekçesi; rastgele/eğitilmemiş baz çizgi raporlamanın gerekçesi.
- Kaynak: Crossref abstract + arXiv 2109.05257 kaydı.
- Büşra notu: Evet, point-adjust’a benziyor; model arızanın yalnızca bir anını yakaladığı hâlde tüm arıza süresince başarılı sayılması, gerçek performansını olduğundan yüksek gösterir.

### [wu2021current] Mevcut TSAD benchmark'ları kusurlu (2021, IEEE TKDE, erken erişim)
- Problem / veri: Yahoo, Numenta, NASA gibi popüler benchmark'ların güvenilirliği; örneklerin çoğunda dört kusurdan en az biri olduğu iddiası.
- Yöntem: Eleştirel analiz; UCR Time Series Anomaly Archive'ın tanıtımı.
- Değerlendirme: Yayınlanmış karşılaştırmaların çoğunun güvenilmez olabileceği, ilerlemenin "yanılsama" olabileceği. Point-adjust ele alınıyor mu: belirlenemedi.
- Genelleme/OOD: Belirlenemedi.
- SatOOD için önemi: SMAP/MSL dahil mevcut veri kümelerinin zayıflığı → etiketi fizikten ve enjeksiyondan kesin bilinen sentetik veriye gerekçe (bu bağlantı bizim yorumumuz).
- Kaynak: arXiv 2009.13807 abstract. Not: nihai cilt/sayfa doğrulanamadı (yalnız erken erişim kaydı).

### ★ [garg2022evaluation] Çok değişkenli zaman serisinde AD ve teşhis değerlendirmesi (2022, IEEE TNNLS)
- Problem / veri: Siber-fiziksel sistemlerden çok değişkenli zaman serileri; denetimsiz/yarı-denetimli derin yöntemlerin ortak veri ve metrikle karşılaştırılması.
- Yöntem: 10 model × 4 skorlama fonksiyonu ızgarası (model ve skorlama bağımsız değiştiriliyor).
- Değerlendirme: Mevcut metrikler olayları hesaba katmıyor ya da rastgele/hep-pozitif dedektörleri ayıramıyor → **composite F-score (Fc1)** önerisi. Dinamik skorlama statikten belirgin iyi; skorlama seçimi çoğu zaman model seçiminden önemli.
- Genelleme/OOD: Belirlenemedi (abstract).
- SatOOD için önemi: Ana metriğimiz composite F1'in birincil kaynağı. Kanal bazlı basit bir AE'nin güçlü çıkması AE baz çizgimiz için referans. (Fc1 tanımı **teyit edildi** (2026-10-26, T46): §VII-A Denk. 5, "harmonic mean of the time-wise precision, Pr_t and event-wise recall, Rec_e".)
- Kaynak: Crossref abstract + arXiv 2109.11428 kaydı.
- Büşra notu: İkisi de önemli; çünkü yangınları kaçırmamak kadar yanlış alarmları azaltmak da önemlidir ve Composite F1, modelin hem arızaları yakalamasını hem de gereksiz alarm vermemesini birlikte değerlendirir.

### [paparrizos2022tsbuad] TSB-UAD tek değişkenli TSAD benchmark paketi (2022, PVLDB)
- Problem / veri: Kapsamlı benchmark yokluğu; özel ya da yanlı sentetik veri ve az sayıda veri kümesi "ilerleme yanılsaması" yaratıyor. 13 766 seri (18 mevcut kümeden 1980; 126 sınıflandırma kümesinden 958; dönüşümle anomali eklenmiş 10 828).
- Yöntem: 100+ makaleden veri derleme ve standartlaştırma; anomali enjekte eden veri dönüşümleri.
- Değerlendirme: 12 yöntem; metrik ve PA kullanımı belirlenemedi.
- Genelleme/OOD: Açıkça değil; yöntemlerin bir veri kümesinde çok iyi, başkasında kötü olması problem olarak belirtilmiş.
- SatOOD için önemi: "Yanlı sentetik veri" uyarısı bizim için de risk; fizik tabanlı, parametrik enjeksiyonu bu yanlılığa karşı gerekçelendirmeliyiz.
- Kaynak: Crossref abstract.

### [paparrizos2022volume] Volume Under the Surface — VUS (2022, PVLDB)
- Problem / veri: Aralığa yayılan anomalilerde noktasal P/R/F'nin kusurları; ölçü seçimi deney sonucunu yanlılaştırabilir.
- Yöntem: Ölçülerin gürültü, hizalama kayması ve anomali oranına karşı sağlamlık analizi; AUC-ROC/AUC-PR'nin aralık tabanlı genişletmesi; eşikten bağımsız, parametresiz VUS ailesi.
- Değerlendirme: Eşikten bağımsız ölçüler daha uygun bulunmuş. PA: belirlenemedi.
- Genelleme/OOD: Belirlenemedi.
- SatOOD için önemi: Eşikli Fc1'e karşı olası hakem argümanı. Bizim yorumumuz: FAR-hedefli eşik operasyonel olarak zorunlu; AUPRC (ve gerekirse VUS) tamamlayıcı olarak raporlanır.
- Kaynak: Crossref abstract.

## C. Derin özkodlayıcı / Transformer AD

### [malhotra2016lstm] EncDec-AD: LSTM kodlayıcı-çözücü (2016, ICML AD Workshop)
- Problem / veri: Çok sensörlü makinelerde (motor, araç) AD; power demand, space shuttle, ECG ve iki gerçek motor veri kümesi.
- Yöntem: Yalnız normal dizilerle eğitilen LSTM kodlayıcı-çözücü; skor = yeniden kurma hatası.
- Değerlendirme: P, R, Fβ (β < 1), TPR/FPR. Eşik normal + anomalili doğrulama dizilerinde Fβ'yı maksimize eder (az da olsa etiketli anomali kullanır). PA yok; dizi düzeyi.
- Genelleme/OOD: Açık OOD deneyi yok; gerekçe: yalnız normal gördüğü için anomali verisi yok/seyrekken kullanılabilir.
- SatOOD için önemi: LSTM-AE baz çizgimizin doğrudan öncülü; eşik seçiminde etiketli anomali kullanmanın sızıntı riskine somut örnek (bizde eşik yalnız val-nominal'den).
- Kaynak: arXiv 1607.00148 tam metin.

### [su2019robust] OmniAnomaly: stokastik RNN (2019, KDD)
- Problem / veri: Sunucu ve uzay aracı gibi varlıkların çok değişkenli telemetrisi; SMAP, MSL ve yazarların yayımladığı SMD.
- Yöntem: GRU tabanlı stokastik RNN, stokastik değişken bağlantısı, planar normalizing flow; skor = yeniden kurma olasılığı; tek değişkenli bileşenlerle yorumlama.
- Değerlendirme: P/R/F1; eşik POT (uç değer teorisi) ile otomatik; **point-adjust var** (segmentte bir nokta yakalanırsa tüm segment yakalanmış sayılır). Genel F1 = 0.86.
- Genelleme/OOD: Görülmemiş arıza tipi deneyi yok; "sağlam" farklı cihazlarda iyi çalışmayı kastediyor.
- SatOOD için önemi: SMAP/MSL'de denetimsiz yöntemin kanonik referansı; PA'yı yaygınlaştıran çalışmalardan biri → sonuçları bizim protokolle doğrudan kıyaslanamaz.
- Kaynak: yazarların camera-ready PDF'i.

### [audibert2020usad] USAD: adversaryal özkodlayıcılar (2020, KDD)
- Problem / veri: Orange'ın BT sistemlerinin otomatik izlenmesi; beş açık veri kümesi + Orange verisiyle fizibilite.
- Yöntem: Adversaryal olarak eğitilen özkodlayıcılar, denetimsiz.
- Değerlendirme: Belirlenemedi (tam metne erişilemedi; PA kullanımı doğrulanamadı).
- Genelleme/OOD: Belirlenemedi; abstract yalnız "sağlamlık" ve "kararlılık" iddia ediyor.
- SatOOD için önemi: Yalnız nominal veriyle eğitilen AE ailesinde KDD düzeyinde referans; ek denetimsiz baz çizgi adayı.
- Kaynak: Semantic Scholar abstract.

### [tuli2022tranad] TranAD: Transformer ile AD ve teşhis (2022, PVLDB)
- Problem / veri: Endüstriyel çok değişkenli zaman serilerinde AD ve kök neden teşhisi; SMAP ve MSL dahil altı açık veri kümesi.
- Yöntem: Transformer kodlayıcı-çözücü, "focus score" ile kendini koşullama, adversaryal eğitim, az veri için MAML.
- Değerlendirme: F1, ROC/AUC; ayrıca eğitim verisinin %20'siyle F1*/AUC*. Eşik POT. PA kullanımı metin taramasında kesinleşmedi.
- Genelleme/OOD: Görülmemiş anomali tipi deneyi yok; "az veriyle eğitim" veri verimliliği, OOD değil.
- SatOOD için önemi: Transformer-AE baz çizgimizin en yakın referansı; POT eşik tartışması.
- Kaynak: arXiv 2201.07284 tam metin taraması.

### [xu2022anomaly] Anomaly Transformer: ilişki farkı (2022, ICLR)
- Problem / veri: Gözetimsiz nokta düzeyinde AD; servis izleme, uzay ve yer bilimleri (SMAP/MSL), su arıtma (SWaT) alanlarından altı benchmark.
- Yöntem: Anomaly-Attention; öğrenilen "series-association" ile Gauss "prior-association" arasındaki farkın minimax ile büyütülüp anomali ölçütü yapılması.
- Değerlendirme: F1; eşik doğrulama verisinin r oranı anomali sayılacak şekilde (SWaT %0.1, SMD %0.5, diğerleri %1); **point-adjust açıkça kullanılıyor**.
- Genelleme/OOD: Görülmemiş anomali tipi deneyi yok.
- SatOOD için önemi: Yüksek atıflı SOTA; PA'lı sonuçların şişirilmiş olabileceği tartışmasında örnek.
- Kaynak: arXiv 2110.02642 tam metin.

## D. Klasik yöntemler

### [liu2008isolation] Isolation Forest (2008, IEEE ICDM)
- Problem / veri: Model tabanlı AD; yaklaşımların çoğu normali profilliyor.
- Yöntem: Normali modellemek yerine anomalileri doğrudan izole etme; alt örneklemeyle doğrusal zaman, düşük bellek.
- Değerlendirme: AUC ve işlem süresi; ORCA, LOF, random forests ile karşılaştırma. Zaman serisi/PA yok.
- Genelleme/OOD: Açıkça değil; eğitim kümesinde anomali olmasa da iyi çalıştığı belirtiliyor.
- SatOOD için önemi: Klasik denetimsiz baz çizgi (T41); yalnız nominal veriyle eğitilebilmesi LOFO protokolüne uygun.
- Kaynak: OpenAlex abstract.

### [scholkopf2001estimating] Yüksek boyutlu dağılımın desteğini kestirme — One-Class SVM (2001, Neural Computation)
- Problem / veri: P'den gelen bir test noktasının S dışında kalma olasılığı önceden belirlenmiş bir değere eşit olacak "basit" bir S kümesi kestirmek.
- Yöntem: S üzerinde pozitif bir f; eğitim verisinin küçük alt kümesi üzerinde kernel açılımı, özellik uzayında ağırlık normuyla düzenlileştirme; kuadratik programlama ardışık optimizasyonla. SVM'in etiketsiz veriye uzantısı.
- Değerlendirme: Teorik istatistiksel analiz; ampirik metrikler belirlenemedi.
- Genelleme/OOD: Yöntem kendisi destek/yenilik kestirimi; OOD genelleme deneyi belirlenemedi.
- SatOOD için önemi: Klasik tek-sınıf baz çizgi (T41). ν (dışarıda kalma oranı) ile FAR-hedefli eşik arasındaki kavramsal benzerlik bizim yorumumuz.
- Kaynak: Crossref abstract.

### [chen2016xgboost] XGBoost (2016, ACM KDD)
- Problem / veri: Ağaç boosting'i büyük ölçekte verimli kılmak.
- Yöntem: Seyrekliğe duyarlı algoritma, ağırlıklı quantile sketch, önbellek erişimi, sıkıştırma, sharding.
- Değerlendirme: Ölçeklenebilirlik; AD değerlendirmesi yok.
- Genelleme/OOD: Yok.
- SatOOD için önemi: Denetimli GBDT baz çizgisi (T44) için atıf. Kodda scikit-learn `HistGradientBoostingClassifier` kullanılıyor (LightGBM'den esinli histogram algoritması); bildiride yazılım atfı scikit-learn'e, algoritma atfı için LightGBM kaydı doğrulanmalı.
- Kaynak: arXiv 1603.02754 abstract.

## E. OOD / açık-küme tanıma

### [hendrycks2017baseline] Softmax tabanlı yanlış sınıflama ve OOD tespiti (2017, ICLR)
- Problem / veri: Sınıflandırıcının yanlış sınıfladığı ve dağılım dışı örnekleri tespit etmek; görüntü, doğal dil, konuşma.
- Yöntem: Maksimum softmax olasılığı (MSP) skor olarak; doğru sınıflanan örneklerde MSP daha yüksek.
- Değerlendirme: Eşikten bağımsız AUROC ve AUPR (taban oranını hesaba katan). PA uygulanmaz.
- Genelleme/OOD: Doğrudan konu; gelecek çalışma olarak known-unknown / unknown-unknown ayrımı.
- SatOOD için önemi: Denetimli sınıflandırıcılarımızın ikili skoru `1 − p(nominal)` MSP ailesinden; görülmemiş aileyi "bilinmeyen" olarak işaretleyip işaretleyemediğini ölçmenin doğal baz çizgisi. AUROC/AUPRC seçimini de destekler.
- Kaynak: arXiv 1610.02136 tam metin.

### [geng2021recent] Açık küme tanıma derlemesi (2021, IEEE TPAMI)
- Problem / veri: Eğitimde tüm sınıflar yok, testte bilinmeyen sınıflar geliyor; görülen sınıfları doğru ayırırken görülmeyenleri ele almak.
- Yöntem: Derleme — tanımlar, model temsilleri, veri kümeleri, değerlendirme ölçütleri, algoritma karşılaştırmaları; zero/few-shot ve reddetmeli sınıflandırma ile ilişkisi.
- Değerlendirme: Belirlenemedi (abstract yalnız "evaluation criteria" diyor).
- Genelleme/OOD: Ana konu.
- SatOOD için önemi: LOFO kurgusu biçimsel olarak bir açık-küme problemi; "görülmemiş arıza ailesi" kavramını bu literatürle adlandırmak için temel atıf.
- Kaynak: arXiv 1811.08581 abstract.

### [yang2024generalized] Genelleştirilmiş OOD tespiti derlemesi (2024, IJCV)
- Problem / veri: AD, yenilik tespiti, açık-küme tanıma, OOD ve aykırı değer tespitinin ayrı gelişmesi tanım karmaşası yaratıyor.
- Yöntem: Beşini özel durum olarak kapsayan "generalized OOD detection" çerçevesi ve alanların gözden geçirilmesi.
- Değerlendirme: Belirlenemedi.
- Genelleme/OOD: Ana konu.
- SatOOD için önemi: Terminolojik konumlandırma: yalnız nominal görerek eğitilen AE = AD/yenilik tespiti; ailesini bilmediği arızayla karşılaşan sınıflandırıcı = açık-küme tanıma.
- Kaynak: arXiv 2110.11334 abstract.

### ★ [ruff2020deep] Deep SAD: derin yarı-denetimli AD (2020, ICLR)
- Problem / veri: Çok etiketsiz + az etiketli normal ve anomali örneği; MNIST, Fashion-MNIST, CIFAR-10 ve klasik AD benchmark'ları. Her kurulumda bir sınıf normal, kalan dokuzu anomali.
- Yöntem: Deep SVDD'nin yarı-denetimli genellemesi; normal verinin gizil dağılımının entropisinin düşük olması gerektiği bilgi kuramsal gerekçesi.
- Değerlendirme: AUC; Wilcoxon işaretli sıra testiyle anlamlılık. PA uygulanmaz.
- Genelleme/OOD: **Açıkça ele alınıyor.** Senaryo (i): etiketli anomaliler dokuz anomali sınıfından yalnız birinden (k_l = 1); testte dokuzu da var (sekizi hiç görülmemiş). Yazarlara göre denetimli ikili sınıflandırıcı az etiketle bu yeni anomalilere karşı kırılgan. Senaryo (iii): etiketli anomali sınıfı sayısı arttıkça denetimli model açığı kapatıyor.
- SatOOD için önemi: Merkezî araştırma sorumuzun doğrudan öncülü; kurgusu LOFO'ya benziyor ama **görüntü** verisinde, zaman serisi / bağlaşık fiziksel sistem değil.
- Kaynak: arXiv 1906.02694 tam metin.
- Büşra notu: Bizim modelimiz 12 arıza ailesinden 11’ini gördüğü için görülmemiş arızalara daha iyi genelleme yapabilir; ancak bu durum, özellikle farklı alt sistemleri etkileyen arızalarda başarısını garanti etmez.

### [neupane2024comparative] Makine arızasında yarı-denetimli AD kıyası; görülmeyen arıza tipi deneyi (2024, PHM Europe)
- Problem / veri: Döner makinelerde titreşim sinyalinden arıza tespiti; üç açık veri kümesi (ör. CWRU rulman).
- Yöntem: Yalnız normal veriyle eğitilen 7 AD yöntemi (Isolation Forest, LOF, OC-SVM, AE/VAE türevleri), istatistiksel öznitelikler ve skalogram görüntüleri (ResNet50/VGG16 öznitelikleri).
- Değerlendirme: F1 vb.; rastgele 70/30 bölmeler (10 tekrar).
- Genelleme/OOD: **Açıkça ele alınıyor (motivasyon deneyi, Şekil 3).** ResNet öznitelikli denetimli Karar Ağacı (normal vs. arızalı) eğitimden 0/1/2 arıza tipi çıkarılarak eğitiliyor, testte bütün tipler var: ortalama F1 0,997 → 0,918 → 0,798. Aynı özniteliklerle yalnız normalden eğitilen Isolation Forest 0,979. Aile zorluğu ayrıca kontrol edilmiyor; tek veri kümesi, tek denetimli model, sinyal titreşim (zaman serisi telemetrisi değil).
- SatOOD için önemi: Görülmeyen arıza tipinde denetimli sınıflandırıcının çöktüğünün, Deep SAD dışındaki **makine arızası** alanından doğrudan öncülü; bildiride atıf şart. Bizim farkımız: çok değişkenli bağlaşık telemetri, aile düzeyinde LOFO, birden çok denetimli/denetimsiz yöntem ve zorluk farkını ayıran Gap/RelRob.
- Kaynak: PHME 2024 tam metin (PDF, §1 ve Şekil 3), DOI içerik müzakeresi.

## F. Uzay FDIR + sentetik/simülasyon veri

### [wander2013innovative] Uyduda yenilikçi FDIR — bilişsel otomasyon (2013, SysTol)
- Problem / veri: Başlığa göre uydu üzerinde FDIR. Abstract erişilemedi (Crossref'te yok, Semantic Scholar'da yayıncı tarafından gizli, açık erişim değil).
- Yöntem: Başlığa göre "cognitive automation"; ayrıntı belirlenemedi.
- Değerlendirme: Belirlenemedi.
- Genelleme/OOD: Belirlenemedi.
- SatOOD için önemi: FDIR bağlamı için bibliyografik referans. **Tam metin okunmadan bildiride içerik iddiası olarak kullanılmamalı.**
- Kaynak: yalnız DOI/BibTeX kaydı.

### [kurtoglu2009systematic] ADAPT elektrik güç sistemi teşhis benchmark'ı (2009, IEEE Aerospace)
- Problem / veri: Teşhis algoritmalarının büyük ölçekli V&V eksikliği; NASA Ames'teki gerçek EPS test düzeneği ADAPT.
- Yöntem: Teşhis teknolojilerini benchmark etmek için resmî çerçeve.
- Değerlendirme: Abstract "performance assessment" diyor; somut metrikler belirlenemedi.
- Genelleme/OOD: Belirlenemedi.
- SatOOD için önemi: EPS arızalarının kontrollü enjekte edildiği, etiketli teşhis verisiyle ortak platformda benchmark'ın öncüsü — ama simülasyon değil fiziksel düzenek. EPS arıza ailelerimiz (T15/T21b) için en yakın emsal.
- Kaynak: NTRS abstract (20100003315).

### [saraygordafshari2024enhanced] Reaksiyon tekerleği arızası, LSTM ve simüle veri (2024, Machines)
- Problem / veri: Yönelim kontrol sisteminde RW arızası tespiti; 1000 simüle zaman serisi; stiction ve rezonans, şiddet %90/%50/%30.
- Yöntem: LSTM + denoising AE; belirli hızlardaki tork bozucularından kaçınan tork dağıtım algoritması.
- Değerlendirme: Çapraz doğrulama, MSE vb.; eşik ve PA belirlenemedi.
- Genelleme/OOD: Görülmemiş arıza türüne genelleme deneyi yok; şiddet parametrik değişiyor.
- SatOOD için önemi: Simülatörle şiddeti kontrol edilen etiketli arıza verisiyle ML eğitmenin doğrudan örneği; ancak tek alt sistem ve iki arıza türü.
- Kaynak: Crossref abstract.

### [xia2027alternating] Uydu yönelim kontrol sisteminde açık-küme bileşik arıza teşhisi (2027, RESS)
- Problem / veri: Uydu ACS'de bilinen tekil arızaları sınıflandırıp etiketsiz bilinmeyen **bileşik** arızaları (ör. RW yatak bozulması + yıldız izleyici kayması) tanımak; açık-küme alan uyarlaması.
- Yöntem: Pekiştirmeli öğrenme ile prototip öğrenmenin dönüşümlü kullanımı; kinetik bilgisi.
- Değerlendirme / Genelleme: Belirlenemedi; abstract'a erişilemedi (yayıncı 403), yalnız künye + arama özeti. Bir **yöntem** önerisi; denetimli/denetimsiz dedektör kıyası değil.
- SatOOD için önemi: Uydu ACS'de "bilinmeyen arıza tipi" sorusunun açık-küme teşhis tarafında ele alındığını gösterir; bizim sorumuz (tespit, aile-dışı genelleme, denetimsiz vs. denetimli) farklı. Bildiride kullanmadan önce tam metin okunmalı.
- Kaynak: Crossref künyesi + DOI içerik müzakeresi (2026-11-10).

### [nasa2026trick] NASA Trick Simulation Environment (yazılım)
- Problem / veri: Simülasyonları kurmak için ortak simülasyon yetenekleri ve araçları (repo açıklaması).
- Yöntem: C++ simülasyon çerçevesi; SatOOD'da 25.1.1 sürümü.
- Değerlendirme / OOD: Uygulanmaz.
- SatOOD için önemi: Simülatör altyapısı → zorunlu yazılım atfı. Repoda resmî CITATION dosyası çıkarsa o tercih edilmeli.
- Kaynak: GitHub API (repo + son sürüm).

---

## Sentez

**(i) Gerçek telemetri veri kümeleri: etiketli ama arıza türleri az ve kontrolsüz.**
*Kaynakların söylediği:* SMAP/MSL [hundman2018detecting], ESA-ADB [kotowski2024european] ve OPSSAT-AD
[ruszczak2025opssat] gerçek görev telemetrisinde uzman etiketli anomaliler sunar; ESA-ADB anomali
tiplerini sınıflandırır ama bölmeleri zamansal/görev evresine göredir, OPSSAT-AD tek sabit bölme kullanır.
[wu2021current] NASA dahil popüler benchmark'ların kusurlu olduğunu, [paparrizos2022tsbuad] yanlı sentetik
verinin ilerleme yanılsaması yaratabileceğini söyler. Kontrollü enjeksiyon örnekleri ya fiziksel bir test
düzeneğinde tek alt sistemle [kurtoglu2009systematic] ya da simülasyonda tek alt sistem ve iki arıza türüyle
[saraygordafshari2024enhanced] sınırlıdır.
*Bizim değerlendirmemiz:* Okunan kaynakların hiçbiri arıza zorluğunu (aile, şiddet, hedef alt sistem)
çok alt sistemli bağlaşık bir simülatörde sistematik olarak değiştirmiyor. Sentetik veri gerekli ama
TSB-UAD'nin uyarısı nedeniyle "yanlı sentetik veri" eleştirisine fizik tabanlı modelleme ve V&V ile cevap vermeliyiz.

**(ii) Değerlendirme pratiğindeki sorunlar.**
*Kaynakların söylediği:* Point-adjust rastgele skoru bile SOTA gösterebilir [kim2022towards]; OmniAnomaly
[su2019robust] ve Anomaly Transformer [xu2022anomaly] PA kullanır. Yaygın metrikler olayları veya önemsiz
dedektörleri ayırt edemez, bu yüzden composite F1 önerilir [garg2022evaluation]. Eşikli noktasal metrikler
aralık anomalilerinde yanlıdır, eşiksiz ölçüler daha sağlamdır [paparrizos2022volume]. Uzay alanında ESA-ADB
olay bazlı ve zamanlama metriklerine geçmiştir. Eşik seçiminde etiketli anomali kullanımı da yaygındır
[malhotra2016lstm].
*Bizim değerlendirmemiz:* SatOOD protokolünün seçimleri (PA yok, composite F1, sonu-hizalı pencere,
eşik yalnız val-nominal'den FAR hedefiyle, tespit gecikmesi, AUPRC tamamlayıcı) bu eleştirilerle örtüşüyor.
PA'lı literatür sonuçları bizim sayılarımızla doğrudan kıyaslanamaz; bildiride bunu açıkça söylemeliyiz.

**(iii) Denetimli/denetimsiz karşılaştırmaları görülen/görülmeyen arıza ayrımı yapıyor mu?**
*Kaynakların söylediği:* C eksenindeki zaman serisi çalışmaları yalnız denetimsiz yöntemleri birbiriyle
karşılaştırır ve anomali tipini eğitim/test arasında bölmez. OPSSAT-AD denetimli yöntemleri en iyi bulur ama
tek bir dağılım-içi bölmede. Görülen/görülmeyen anomali sınıfını açıkça ayıran tek çalışma Deep SAD'dir
[ruff2020deep]: tek anomali sınıfıyla eğitilen denetimli sınıflandırıcının yeni sınıflara genelleyemediğini,
etiketli anomali çeşitliliği arttıkça açığı kapattığını gösterir — ancak görüntü verisinde. Açık-küme ve
OOD literatürü [hendrycks2017baseline, geng2021recent, yang2024generalized] problemi sınıflandırıcı açısından
tanımlar, zaman serisi arıza tespiti verisi kullanmaz.
*Bizim değerlendirmemiz:* Okunan 24 kaynakta, çok değişkenli telemetride ve arıza **ailesi** düzeyinde
leave-one-family-out ile denetimli ve denetimsiz yöntemleri, aile zorluğu farkını ayırarak (Gap/RelRob)
karşılaştıran bir çalışma görmedik. Bu sınırlı bir taramaya dayanır; bildiri öncesi hedefli bir arama
("unseen fault types", "leave-one-fault-out", "fault generalization spacecraft") ile teyit edilmeli.

*Hedefli arama (T64, 2026-11-10).* Web araması (genişletilmiş mod), 7 sorgu: görülmeyen arıza tipi + uzay aracı
telemetrisi; leave-one-fault-out + çok değişkenli zaman serisi; uydu simülatörü + arıza enjeksiyonu + OOD arıza
ailesi; "unknown/novel faults" + denetimli/yarı-denetimli; Tennessee Eastman + görülmeyen arıza; uydu ACS
açık-küme/sıfır-atış teşhis; "generalization gap" + görülmeyen anomali tipi. Öne çıkan adaylar birincil kaynaktan
(tam metin, arXiv API, Crossref) kontrol edildi. Sonuç:
- **Yeni ve doğrudan ilgili öncül:** [neupane2024comparative] titreşim verisinde (CWRU) arıza tiplerini eğitimden
  çıkarınca denetimli sınıflandırıcının F1'i 0,997 → 0,798'e düşüyor, normalden eğitilen Isolation Forest 0,979.
  Yani "denetimli dedektör görülmeyen arıza tipinde çöker" bulgusu görüntü verisinin [ruff2020deep] dışında
  **makine arızasında da** var. Ancak tek veri kümesi, tek denetimli model, tek değişkenli titreşim; aile zorluğu
  kontrol edilmiyor.
- **Uzay telemetrisinde** denetimli/denetimsiz kıyas hâlâ dağılım-içi: [nguyen2026toward] ESA-ADB'de denetimlileri
  daha güçlü buluyor, abstract'ta görülmeyen tip bölmesi yok (OPSSAT-AD ile aynı tablo).
- **Uydu ACS'de bilinmeyen arıza tipi** açık-küme teşhis yöntemi olarak ele alınıyor [xia2027alternating]; bu bir
  yöntem önerisi, dedektör sınıflarının kıyası değil.
- Endüstriyel süreçte (TEP) açık-küme/OOD teşhis yöntemleri ve denetimli vs. normalden eğitilen AE kıyasları var
  (aşağıdaki "eklenmedi" tablosu), ama görülmeyen arıza **ailesi** düzeyinde zorluğu ayıran bir ölçü yok.
- **Bulunamadı:** çok değişkenli (bağlaşık alt sistemli) uzay aracı telemetrisinde, arıza ailesi düzeyinde
  leave-one-family-out ile denetimsiz ve denetimli dedektörleri, aile zorluğunu ayırarak (Gap/RelRob) karşılaştıran
  çalışma.
*Karar:* "to our knowledge" iddiası **korunabilir**, ama (1) telemetri/uzay aracı ve "zorluk kontrol edilerek"
niteleyicileri kalmalı, (2) bildiride [neupane2024comparative] ve [ruff2020deep] öncül olarak anılmalı. PHM özeti
(atıfsız, tek paragraf) bu niteleyicileri zaten taşıyor; değişiklik gerekmiyor. Arama tek kişi, tek gün, web
araması tabanlı; Scopus/IEEE Xplore taraması yapılmadı.

## Boşluk ve katkı (bildiri taslağı)

> Existing spacecraft telemetry benchmarks provide expert-labelled anomalies from real missions
> [hundman2018detecting, kotowski2024european, ruszczak2025opssat], but the fault types they contain are
> few and uncontrolled, and their splits are temporal or fixed. Consequently, the finding that supervised
> detectors outperform unsupervised ones [ruszczak2025opssat, nguyen2026toward] has been reported on fixed,
> in-distribution splits. Evaluation practice is further confounded: point adjustment inflates scores
> [kim2022towards], and common metrics fail to penalize trivial detectors [garg2022evaluation]. Prior evidence
> that supervised detectors fail on unseen anomaly classes comes from image and machinery-vibration benchmarks
> [ruff2020deep, neupane2024comparative], and simulation-based studies of spacecraft faults cover a single
> subsystem and vary only severity [saraygordafshari2024enhanced]. To the best of our knowledge, no work
> quantifies how unsupervised and supervised detectors generalize to fault families unseen during training
> while controlling fault difficulty. We address this gap with a physics-based, coupled multi-subsystem
> satellite simulator with parametric fault injection, a leave-one-family-out protocol, and a
> generalization-gap measure that separates family difficulty from the cost of not having seen a family.

(~155 kelime, atıflar hariç. "to the best of our knowledge" ifadesi (iii)'teki hedefli aramadan (2026-11-10) sonra korundu;
Neupane vd. öncül olarak eklendi.)

> Düzeltme (#48 incelemesi, 2026-10-27): Garg'a atfedilen iddia kaynağın kartındaki ifadeyle hizalandı;
> "only in-distribution" genellemesi "fixed, in-distribution splits" olarak daraltıldı.

## Doğrulanamadı / eklenmedi

| Aday | Durum |
|---|---|
| Poll vd. 2007, "Advanced Diagnostics and Prognostics Testbed" (ADAPT) | Crossref/NTRS'de birincil kayıt bulunamadı (muhtemelen DOI'siz DX-2007 bildirisi) → yerine kurtoglu2009systematic. |
| Wander & Förstner 2013, uydu FDIR "state of the art" derlemesi | DOI kaydı bulunamadı; yalnız aynı yazarların SysTol 2013 bildirisi doğrulandı (abstract'sız). |
| Zolghadri FDIR derlemesi | Bulunan kayıt (10.1016/j.paerosci.2024.101008) uçak sistemleri üzerine → kapsam dışı. |
| "Unified Spacecraft Anomaly Detection Benchmark" (TechRxiv) | Yalnız arama sonucunda görüldü, kayıt açılmadı. |
| Fuertes vd. 2018, NOSTRADAMUS (SpaceOps, 10.2514/6.2018-2559) | Yalnız arama sonucunda görüldü, kayıt açılmadı. |
| Wu & Keogh nihai cilt/sayfa (vol. 35, 2023?) | Yalnız Semantic Scholar'da; birincil kayıt erken erişim → bib'de erken erişim bilgisi. |
| LightGBM (NeurIPS 2017) | Denenmedi. T44 GBDT'si sklearn'ün LightGBM'den esinli histogram algoritmasını kullanıyor → algoritma atfı için doğrulanıp eklenmeli. |
| "Benchmarking Machine Learning Fault Detection Methods on the Tennessee Eastman Process Dataset" (ChemRxiv, 10.26434/chemrxiv.10001628) | T64 aramasında görüldü (denetimli sınıflandırıcılar vs. normalden eğitilen AE, bağımsız üretilmiş veriye genelleme); PDF 403, tarih bilgisi tutarsız → okunmadı. |
| Wang vd. 2023, GOOFD (arXiv 2306.15266) | Abstract okundu: genelleştirilmiş OOD arıza teşhisi yöntemi (iç karşıtlıklı öğrenme + Mahalanobis); dedektör sınıfı kıyası değil → eklenmedi. |
| SpaceOps 2025 #480 (denetimsiz + denetimli topluluk) | Yalnız arama özetinde görüldü, kayıt açılmadı. |

Doğrulanmış ama eksen sınırı nedeniyle eklenmeyen (gerekirse eklenebilir): Schmidl vd. 2022 PVLDB
(10.14778/3538598.3538602, 71 algoritma kıyası); Ruff vd. 2021 Proc. IEEE "A Unifying Review of Deep and
Shallow Anomaly Detection" (10.1109/JPROC.2021.3052449).
