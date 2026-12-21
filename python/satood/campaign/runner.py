"""Kampanya koşucusu (DS-02, T22): planı N işçiyle koşturur, her koşuyu atomik bırakır, kaldığı yerden devam eder.

Bir koşunun adımları (hepsi `<ham>/.tmp_<run_id>/` içinde; bitince dizin `<ham>/<run_id>/` adına taşınır):

    1. params.json                plan + sürüm bilgisi (sim_commit, …)
    2. ön koşu                    satood_run --params … --preroll initial.json  (arızasız; koşunun başında biter)
    3. params.json += initial     ön koşunun son durumu + sağlık ölçüleri (preroll_check)
    4. koşu                       host: satood_run --params …   |   trick: S_main RUN_campaign/input.py (Docker)
    5. denetim, temizlik, rename  yarıda kalan koşu görünmez (ADR-003); tamamlanma işareti dizinin kendisidir

Ham dizin T23 dönüştürücüsünün okuduğu sözleşmedir (docs/notes/DATA_PIPELINE.md). `convert_to` verilirse koşular
partiler hâlinde koşturulur → dönüştürülür → ham hâli silinir (2 700 koşunun ham CSV'si diske sığmaz).
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import threading
import time
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import dataclass, field
from pathlib import Path

from satood.campaign.plan import REPO, Recipe, make_plan
from satood.io import convert

HOST_BINARY = REPO / "build" / "cpp" / "satood_run"
TRICK_IMAGE = "satood/trick:25.1.1"
RESIDUAL_WARN_K = 0.5  # ön koşunun son iki yörüngesi arasındaki en büyük düğüm sıcaklığı farkı bunu aşarsa uyarı
LOG_NAME = "campaign_log.jsonl"


class RunFailed(RuntimeError):
    """Tek bir koşu tamamlanamadı (simülatör hatası, sağlık denetimi)."""


def sim_commit(repo: Path = REPO) -> str:
    """Simülatörü belirleyen commit; simülatör ya da yapılandırma dosyaları değişmişse `-dirty` eki."""
    def git(*args: str) -> str:
        return subprocess.run(["git", "-C", str(repo), *args], capture_output=True, text=True, check=True).stdout
    try:
        head = git("rev-parse", "HEAD").strip()
        dirty = git("status", "--porcelain", "--", "sim/models", "sim/S_define", "sim/Modified_data",
                    "sim/RUN_campaign", "tests/cpp/tools", "configs").strip()
    except (OSError, subprocess.CalledProcessError):
        return "unknown"
    return head + ("-dirty" if dirty else "")


def _run(cmd: list[str], log: Path, what: str, env: dict | None = None) -> None:
    with open(log, "a", encoding="utf-8") as out:
        out.write(f"$ {' '.join(cmd)}\n")
        out.flush()
        code = subprocess.run(cmd, stdout=out, stderr=subprocess.STDOUT, env=env).returncode
    if code != 0:
        tail = "".join(log.read_text(encoding="utf-8", errors="replace").splitlines(keepends=True)[-6:])
        raise RunFailed(f"{what} {code} koduyla çıktı:\n{tail}")


class HostBackend:
    """Trick'siz zamanlayıcı (`satood_run`): testler, geliştirme, CI. Yayınlanan veri kümesi için değil."""

    name = "host"
    csv_name = "telemetry.csv"

    def __init__(self, binary: Path = HOST_BINARY):
        self.binary = Path(binary)

    def prepare(self, raw_root: Path) -> dict:
        if not self.binary.exists():
            raise FileNotFoundError(f"{self.binary} yok (önce: make test-cpp)")
        return {"source": "satood_run", "sim_commit": sim_commit()}

    def preroll(self, work: Path) -> None:
        _run([str(self.binary), "--params", str(work / "params.json"), "--preroll", str(work / "initial.json")],
             work / "run.log", "ön koşu")

    def simulate(self, work: Path) -> None:
        _run([str(self.binary), "--params", str(work / "params.json"), "--out", str(work / self.csv_name),
              "--labels", "--events", str(work / "events.json")], work / "run.log", "koşu")


class TrickBackend:
    """Trick simülasyonu, Docker imajında (yayınlanan veri kümesinin kaynağı). Ön koşu aynı imajda derlenen
    Trick'siz zamanlayıcıyla yapılır: aynı derleyici ve libm, yani başlangıç durumu imajla birlikte sabittir."""

    name = "trick"
    csv_name = "log_telemetry.csv"
    keep = ("params.json", "log_telemetry.csv", "events.json", "run.log")

    def __init__(self, image: str = TRICK_IMAGE, repo: Path = REPO):
        self.image, self.repo = image, Path(repo)
        self.raw_root: Path | None = None

    def _docker(self, script: str) -> list[str]:
        return ["docker", "run", "--rm", "-v", f"{self.repo}:/work", "-v", f"{self.raw_root}:/raw", "-w", "/work/sim",
                self.image, "bash", "-c", script]

    def prepare(self, raw_root: Path) -> dict:
        self.raw_root = Path(raw_root).resolve()
        if not list((self.repo / "sim").glob("S_main_*.exe")):
            raise FileNotFoundError("sim/S_main_*.exe yok (önce: make sim)")
        out = subprocess.run(self._docker("bash scripts_in_image/build_reference.sh && trick-version -v"),
                             capture_output=True, text=True)
        if out.returncode != 0:
            raise RuntimeError(f"Trick imajı hazırlanamadı:\n{out.stdout}{out.stderr}")
        digest = subprocess.run(["docker", "image", "inspect", self.image, "--format",
                                 "{{if .RepoDigests}}{{index .RepoDigests 0}}{{else}}{{.Id}}{{end}}"],
                                capture_output=True, text=True, check=True).stdout.strip()
        return {"source": "trick", "sim_commit": sim_commit(self.repo),
                "trick_version": out.stdout.strip().splitlines()[-1], "image_digest": digest}

    def preroll(self, work: Path) -> None:
        d = f"/raw/{work.name}"
        _run(self._docker(f"build/satood_run --params {d}/params.json --preroll {d}/initial.json"),
             work / "run.log", "ön koşu")

    def simulate(self, work: Path) -> None:
        d = f"/raw/{work.name}"
        # -O: veri kaydı ve günlükler RUN_campaign yerine koşunun kendi dizinine (paralel koşular çakışmaz).
        _run(self._docker(f"SATOOD_PARAMS={d}/params.json SATOOD_OUT={d} ./S_main_*.exe RUN_campaign/input.py -O {d}"),
             work / "run.log", "Trick koşusu")
        for extra in work.iterdir():  # Trick'in yan dosyaları (send_hs, S_run_summary, *.header, …)
            if extra.name not in self.keep and extra.name != "initial.json":
                shutil.rmtree(extra) if extra.is_dir() else extra.unlink()


BACKENDS = {"host": HostBackend, "trick": TrickBackend}


def plan_part(params: dict, plan_entry: dict) -> dict:
    """Koşunun params.json'ından planın belirlediği anahtarlar (devam kararında plan ile karşılaştırılır)."""
    return {k: params.get(k) for k in plan_entry}


def check_preroll(diagnostics: dict) -> None:
    """Ön koşunun sağlık denetimi: arızasız işletim SAFE'e girmemeli ve koşunun başladığı fazda bitmeli."""
    if diagnostics.get("safe_entries", 0) != 0:
        raise RunFailed(f"ön koşu SAFE'e girdi ({diagnostics['safe_entries']} kez): bu rejimde arızasız işletim "
                        "sürdürülemiyor; koşu veri kümesine alınmaz")
    if abs(diagnostics.get("arg_lat_error_deg", 0.0)) > 0.01:
        raise RunFailed(f"ön koşu koşunun fazında bitmedi (fark {diagnostics['arg_lat_error_deg']}°)")


def execute_run(entry: dict, raw_root: Path, backend, provenance: dict) -> dict:
    """Bir koşuyu baştan sona üretir ve atomik olarak `<raw_root>/<run_id>/` adına bırakır."""
    run_id = entry["run_id"]
    final, work = raw_root / run_id, raw_root / f".tmp_{run_id}"
    for stale in (work, raw_root / f".failed_{run_id}"):
        if stale.exists():
            shutil.rmtree(stale)
    work.mkdir(parents=True)
    started = time.monotonic()
    try:
        params = dict(entry) | provenance
        (work / "params.json").write_text(json.dumps(params, indent=1) + "\n", encoding="utf-8")
        backend.preroll(work)
        pre = json.loads((work / "initial.json").read_text(encoding="utf-8"))
        check_preroll(pre["diagnostics"])
        params |= {"initial": pre["initial"], "preroll_check": pre["diagnostics"]}
        (work / "params.json").write_text(json.dumps(params, indent=1) + "\n", encoding="utf-8")
        (work / "initial.json").unlink()
        backend.simulate(work)
        with open(work / backend.csv_name, "rb") as f:
            rows = sum(1 for _ in f) - 1
        if rows != entry["duration_s"] + 1:
            raise RunFailed(f"{backend.csv_name}: {rows} satır, beklenen {entry['duration_s'] + 1}")
        if not (work / "events.json").exists():
            raise RunFailed("events.json yazılmadı")
        os.replace(work, final)
    except Exception as e:  # noqa: BLE001 — tek koşunun hatası kampanyayı durdurmaz; dizin inceleme için kalır
        if work.exists():
            os.replace(work, raw_root / f".failed_{run_id}")
        return {"run_id": run_id, "status": "failed", "wall_s": round(time.monotonic() - started, 2),
                "error": f"{type(e).__name__}: {e}"}
    return {"run_id": run_id, "status": "done", "wall_s": round(time.monotonic() - started, 2),
            "residual_k": pre["diagnostics"].get("residual_k")}


@dataclass
class Summary:
    planned: int = 0
    skipped: int = 0  # önceki çağrıda tamamlanmış
    done: int = 0
    failed: dict = field(default_factory=dict)  # run_id → hata
    rejected: dict = field(default_factory=dict)  # dönüştürücünün reddettikleri (convert_to ile)
    max_residual_k: float = 0.0
    wall_s: float = 0.0

    @property
    def ok(self) -> bool:
        return not self.failed and not self.rejected


def _existing(entry: dict, raw_root: Path, out_root: Path | None) -> bool:
    """Koşu daha önce tamamlanmış mı? Başka bir planla üretilmiş dizin sessizce kabul edilmez."""
    for where in ([out_root / "runs"] if out_root else []) + [raw_root]:
        path = where / entry["run_id"] / "params.json"
        if not path.exists():
            continue
        if plan_part(json.loads(path.read_text(encoding="utf-8")), entry) != entry:
            raise ValueError(f"{path.parent} başka bir planla üretilmiş (reçete ya da faults.yaml değişmiş); "
                             "dizini silin ya da ayrı bir ham / çıktı kökü kullanın")
        return True
    return False


def run_campaign(recipe: Recipe, raw_root: Path, backend=None, jobs: int = 1, select: slice | None = None,
                 convert_to: Path | None = None, version: str | None = None, batch: int = 120,
                 report=print) -> Summary:
    """Reçetenin koşularını üretir. `select` planın bir dilimi (ör. `slice(0, 10)`).

    Kaldığı yerden devam: tamamlanmış koşu atlanır; yarıda kalmış (`.tmp_*`) ya da hatalı (`.failed_*`) koşu
    yeniden koşulur. `convert_to` verilirse her partiden sonra T23 dönüştürücüsü çağrılır ve dönüştürülen ham
    dizinler silinir; sonunda index ve manifest yazılır (`version` zorunlu).
    """
    backend = backend or HostBackend()
    raw_root = Path(raw_root)
    raw_root.mkdir(parents=True, exist_ok=True)
    out_root = Path(convert_to) if convert_to else None
    if out_root and not version:
        raise ValueError("convert_to ile birlikte veri kümesi sürümü (version) gerekir")
    plan = make_plan(recipe)[select or slice(None)]
    summary = Summary(planned=len(plan))
    todo = [e for e in plan if not _existing(e, raw_root, out_root)]
    summary.skipped = len(plan) - len(todo)
    started = time.monotonic()
    provenance: dict = {}
    if todo:
        provenance = backend.prepare(raw_root)
        if provenance.get("sim_commit", "").endswith("-dirty"):
            report("UYARI: simülatör ya da yapılandırma dosyalarında commit edilmemiş değişiklik var "
                   "(sim_commit …-dirty); yayınlanacak veri kümesi temiz bir commit'ten üretilmeli")
    lock, last = threading.Lock(), [0.0]

    def finished(result: dict) -> None:
        with lock:
            if result["status"] == "done":
                summary.done += 1
                summary.max_residual_k = max(summary.max_residual_k, result.get("residual_k") or 0.0)
            else:
                summary.failed[result["run_id"]] = result["error"]
            with open(raw_root / LOG_NAME, "a", encoding="utf-8") as log:
                log.write(json.dumps(result | {"backend": backend.name}, ensure_ascii=False) + "\n")
            n = summary.done + len(summary.failed)
            now = time.monotonic()
            if now - last[0] >= 5.0 or n == len(todo):
                last[0] = now
                rate = n / max(now - started, 1e-9)
                report(f"[{n:>5}/{len(todo)}] tamam {summary.done}, hata {len(summary.failed)} | "
                       f"{rate:.2f} koşu/s | kalan ≈ {(len(todo) - n) / max(rate, 1e-9) / 60:.1f} dk")

    for lo in range(0, len(todo), batch if out_root else max(len(todo), 1)):
        chunk = todo[lo:lo + batch] if out_root else todo
        pool = ThreadPoolExecutor(max_workers=max(1, jobs))  # işçiler alt süreç bekler: iş parçacığı yeter
        try:
            for future in as_completed([pool.submit(execute_run, e, raw_root, backend, provenance) for e in chunk]):
                finished(future.result())
        finally:
            # Ctrl-C: sıradaki koşular iptal edilir, süren koşular biter ya da `.tmp_*` olarak kalır (sonraki
            # çağrı yeniden koşar). Bu olmadan kesme, kuyruktaki bütün koşular bitene kadar beklerdi.
            pool.shutdown(wait=True, cancel_futures=True)
        if out_root:
            convert.convert_all(raw_root, out_root, jobs=max(1, jobs))
            for e in chunk:  # veri kümesine giren koşunun ham hâli silinir; reddedilen inceleme için kalır
                if (out_root / "runs" / e["run_id"]).exists() and (raw_root / e["run_id"]).exists():
                    shutil.rmtree(raw_root / e["run_id"])
    if out_root:
        if any(p.is_dir() and not p.name.startswith(".") for p in raw_root.iterdir()):
            convert.convert_all(raw_root, out_root, jobs=max(1, jobs))  # önceki çağrıdan kalan ham koşular
        convert.build_index(out_root)
        convert.write_manifest(out_root, version)
        rejected = json.loads((out_root / "rejected.json").read_text(encoding="utf-8")) \
            if (out_root / "rejected.json").exists() else {}
        summary.rejected = {rid: why for rid, why in rejected.items() if rid in {e["run_id"] for e in plan}}
    summary.wall_s = round(time.monotonic() - started, 1)
    if summary.max_residual_k > RESIDUAL_WARN_K:
        report(f"UYARI: ön koşu sonunda yörüngeden yörüngeye sıcaklık farkı {summary.max_residual_k:.2f} K "
               f"(> {RESIDUAL_WARN_K} K): preroll_orbits dengeye yetmiyor")
    return summary


def status(recipe: Recipe, raw_root: Path, convert_to: Path | None = None) -> dict:
    """Planın ne kadarı üretilmiş (dosya sistemine bakarak; hiçbir şey koşturmaz)."""
    raw_root, out_root = Path(raw_root), Path(convert_to) if convert_to else None
    plan = make_plan(recipe)
    done = sum(_existing(e, raw_root, out_root) for e in plan)
    failed = sorted(p.name.removeprefix(".failed_") for p in raw_root.glob(".failed_*")) if raw_root.exists() else []
    return {"planned": len(plan), "done": done, "failed": failed}
