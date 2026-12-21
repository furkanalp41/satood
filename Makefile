IMAGE      ?= satood/trick:25.1.1
GHCR_IMAGE ?= ghcr.io/furkanalp41/satood-trick:25.1.1
DOCKER_RUN  = docker run --rm -it -v $(CURDIR):/work -w /work $(IMAGE)
DOCKER_EXEC = docker run --rm -v $(CURDIR):/work -w /work/sim $(IMAGE)

.PHONY: pull push-image image shell sim run-nominal run-fault run-campaign campaign sim-clean test-cpp test-py lint codegen tasks prompts mock dataset-convert check claude plan web web-test web-serve

pull:             ## Hazır Trick imajını GHCR'den çek (derlemeye gerek yok; gh'de read:packages yetkisi gerekir)
	gh auth token | docker login ghcr.io -u "$$(gh api user --jq .login)" --password-stdin
	docker pull $(GHCR_IMAGE)
	docker tag $(GHCR_IMAGE) $(IMAGE)

push-image:       ## (bakımcı) yerel imajı GHCR'ye yükle; write:packages gerekir
	docker tag $(IMAGE) $(GHCR_IMAGE)
	docker push $(GHCR_IMAGE)

image:            ## Trick Docker imajını kaynaktan derle (pull çalışmazsa)
	docker build -f docker/Dockerfile.trick -t $(IMAGE) .

shell:            ## Trick imajında etkileşimli kabuk
	$(DOCKER_RUN) bash

# Trick, kütüphane bağımlılık listesini sim/build içinde önbelleğe alır; dal değişince (yeni model .hh/.cpp)
# liste güncellenmeyip link hatası (undefined reference) verebilir. S_define veya model başlıkları son
# derlemeden beri değiştiyse önce temiz derleme yapılır.
SIM_STAMP = sim/build/.satood_stamp

sim:              ## Trick simülasyonunu derle (Docker; S_define/başlık değişince otomatik temiz derleme)
	@stamp=$$(cat sim/S_define $$(find sim/models -name '*.hh' | sort) | sha256sum | cut -c1-16); \
	if [ -d sim/build ] && [ "$$(cat $(SIM_STAMP) 2>/dev/null)" != "$$stamp" ]; then \
		echo "S_define/model başlıkları değişti -> temiz Trick derlemesi"; $(MAKE) --no-print-directory sim-clean; fi; \
	$(DOCKER_EXEC) trick-CP && echo $$stamp > $(SIM_STAMP)

run-nominal: sim  ## RUN_nominal koşusu + duman testi (zaman semantiği, şema, yörünge)
	$(DOCKER_EXEC) bash -c './S_main_*.exe RUN_nominal/input.py > RUN_nominal/run.log 2>&1 || (tail -30 RUN_nominal/run.log; exit 1)'
	@# Trick'siz referans kosu (Spacecraft zamanlayicisi), Trick ile AYNI imajda derlenir; duman testi ikisini karsilastirir.
	$(DOCKER_EXEC) bash scripts_in_image/reference_run.sh
	uv run python scripts/sim_smoke_check.py

run-fault: sim    ## RUN_fault koşusu (8 arıza: altı sensör ailesi + iki bileşen) + Trick ↔ Spacecraft karşılaştırması
	@# Once: gecersiz ariza kaydi simulasyonu baslangicta, hata koduyla durdurmali.
	$(DOCKER_EXEC) bash -c 'if ./S_main_*.exe RUN_fault_invalid/input.py > RUN_fault_invalid/run.log 2>&1; then echo "HATA: gecersiz FaultSpec ile kosu basladi"; exit 1; fi; grep -q "invalid FaultSpec" RUN_fault_invalid/run.log || (tail -20 RUN_fault_invalid/run.log; echo "HATA: beklenen hata iletisi yok"; exit 1)'
	$(DOCKER_EXEC) bash -c './S_main_*.exe RUN_fault/input.py > RUN_fault/run.log 2>&1 || (tail -30 RUN_fault/run.log; exit 1)'
	$(DOCKER_EXEC) bash scripts_in_image/reference_run.sh RUN_fault
	uv run python scripts/sim_fault_check.py

run-campaign: sim ## Duman reçetesi Trick ile uçtan uca + aynı params.json ile Trick ↔ Spacecraft karşılaştırması (T22)
	uv run python scripts/sim_campaign_check.py

# Kampanya (T22). Örnek: make campaign RECIPE=small JOBS=8
#                        make campaign RECIPE=full OUT=data/satood-v1.0 VERSION=1.0 JOBS=8
# BACKEND=trick (varsayılan, Docker; önce `make sim`) ya da host (Trick'siz zamanlayıcı; önce `make test-cpp`).
# Ham koşular RAW altına (varsayılan raw/<reçete>). OUT verilirse koşular partiler hâlinde dönüştürülür ve ham
# hâlleri silinir (ham CSV koşu başına ~13 MB; 3 000 koşu ham hâlde ~38 GB tutardı).
campaign:         ## Kampanya reçetesini koştur (kaldığı yerden devam eder): make campaign RECIPE=small JOBS=8
	uv run python -m satood.campaign run configs/campaign/$(or $(RECIPE),small).yaml \
		--raw $(or $(RAW),raw/$(or $(RECIPE),small)) --backend $(or $(BACKEND),trick) --jobs $(or $(JOBS),4) \
		$(if $(OUT),--convert-to $(OUT) --version $(VERSION))

sim-clean:
	$(DOCKER_EXEC) bash -c 'trick-CP -c 2>/dev/null; rm -rf build S_main_*.exe S_source.* makefile .S_library_* trick.zip RUN_*/log_* RUN_*/S_* RUN_*/*.header'

test-cpp:         ## C++ model testleri (host, Trick gerekmez)
	cmake -S tests/cpp -B build/cpp -DCMAKE_BUILD_TYPE=Release >/dev/null
	cmake --build build/cpp -j
	ctest --test-dir build/cpp --output-on-failure

test-py:          ## Python testleri
	uv run --extra classic pytest -q  # classic olmadan sklearn testleri sessizce atlanır

lint:
	uv run ruff check .

codegen:          ## channels.yaml/faults.yaml -> üretilmiş dosyalar
	uv run python scripts/gen_channels.py

tasks:            ## planning/tasks.yaml -> docs/TASKS.md
	uv run python scripts/render_tasks.py

prompts:          ## eksik görev prompt'larını (stub) üret
	uv run python scripts/render_prompts.py

claude:           ## Claude Code oturumunu sıradaki görevle aç
	claude "/basla"

plan:             ## bu haftaki görevlerim
	uv run python scripts/claude/plan.py list

mock:             ## data/mock sahte veri kümesi
	uv run python -m satood.mock --out data/mock --nominal 20 --faulty 60

dataset-convert:  ## Ham koşular → veri kümesi: make dataset-convert RAW=raw OUT=data/satood-v1.0 VERSION=1.0 [JOBS=4]
	uv run python -m satood.io.convert $(RAW) $(OUT) --version $(VERSION) --jobs $(or $(JOBS),1)

web:              ## Simülatörü tarayıcı için derle (WebAssembly; em++ yoksa Docker emscripten/emsdk) + three.js'i indir
	bash web/build.sh
	bash web/fetch_three.sh
	python3 web/make_page.py

web-test: web     ## Web derlemesinin duman testi (Node): görev çizelgesi + yerel derlemeyle 50 kanal karşılaştırması
	cmake -S tests/cpp -B build/cpp -DCMAKE_BUILD_TYPE=Release >/dev/null
	cmake --build build/cpp -j --target satood_run
	./build/cpp/satood_run --out build/web_reference.csv
	node web/test/smoke.mjs build/web_reference.csv

web-serve:        ## Web sürümünü http://127.0.0.1:8791 adresinde sun (önce: make web)
	python3 -m http.server 8791 --bind 127.0.0.1 --directory web

check: lint test-cpp test-py  ## CI'nın yerel karşılığı (test-py, test-cpp'nin derlediği satood_run'ı kullanır)
	uv run python scripts/gen_channels.py --check
