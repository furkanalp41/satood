IMAGE      ?= satood/trick:25.1.1
DOCKER_RUN  = docker run --rm -it -v $(CURDIR):/work -w /work $(IMAGE)
DOCKER_EXEC = docker run --rm -v $(CURDIR):/work -w /work/sim $(IMAGE)

.PHONY: image shell sim run-nominal sim-clean test-cpp test-py lint codegen tasks prompts mock check claude plan

image:            ## Trick Docker imajını derle
	docker build -f docker/Dockerfile.trick -t $(IMAGE) .

shell:            ## Trick imajında etkileşimli kabuk
	$(DOCKER_RUN) bash

sim:              ## Trick simülasyonunu derle (Docker)
	$(DOCKER_EXEC) trick-CP

run-nominal: sim  ## RUN_nominal koşusu
	$(DOCKER_EXEC) bash -c './S_main_*.exe RUN_nominal/input.py'

sim-clean:
	$(DOCKER_EXEC) bash -c 'trick-CP -c 2>/dev/null; rm -rf build S_main_*.exe S_source.* makefile .S_library_* trick.zip RUN_*/log_* RUN_*/S_* RUN_*/*.header'

test-cpp:         ## C++ model testleri (host, Trick gerekmez)
	cmake -S tests/cpp -B build/cpp -DCMAKE_BUILD_TYPE=Release >/dev/null
	cmake --build build/cpp -j
	ctest --test-dir build/cpp --output-on-failure

test-py:          ## Python testleri
	uv run pytest -q

lint:
	uv run ruff check .

codegen:          ## channels.yaml/faults.yaml -> üretilmiş dosyalar
	python3 scripts/gen_channels.py

tasks:            ## planning/tasks.yaml -> docs/TASKS.md
	python3 scripts/render_tasks.py

prompts:          ## eksik görev prompt'larını (stub) üret
	uv run python scripts/render_prompts.py

claude:           ## Claude Code oturumunu sıradaki görevle aç
	claude "/basla"

plan:             ## bu haftaki görevlerim
	uv run python scripts/claude/plan.py list

mock:             ## data/mock sahte veri kümesi
	uv run python -m satood.mock --out data/mock --nominal 20 --faulty 60

check: lint test-py test-cpp  ## CI'nın yerel karşılığı
	python3 scripts/gen_channels.py --check
