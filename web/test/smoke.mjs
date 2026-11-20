// Tarayıcı derlemesinin duman testi (Node'da koşar): node web/test/smoke.mjs [referans.csv]
//
// 1. WebAssembly ve saf-JS derlemeleri yüklenir; iki yörünge (11 400 s) koşturulur; ikisi bit-aynı olmalı.
// 2. Görev zaman çizelgesi, veri dengesi ve SoC, Trick duman testiyle aynı ölçütlerle denetlenir.
// 3. Referans CSV verilirse (build/cpp/satood_run --out ...) 50 kanal yerel derlemeyle karşılaştırılır.
//    Tarayıcı derlemesi başka bir libm kullanır (musl); bayraklar birebir aynı, sürekli kanallar tam ölçeğin
//    1e-9'u içinde olmalıdır (ölçülen: 5e-14).
// 4. Demo arıza enjektörü: bozuk batarya termistörü sağlıklı uyduyu SAFE'e sokar; panel bozulması gücü yarıya indirir.
import { createRequire } from "node:module";
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import path from "node:path";

const require = createRequire(import.meta.url);
const here = path.dirname(fileURLToPath(import.meta.url));
const errors = [];
const check = (ok, msg) => { if (!ok) errors.push(msg); };

async function load(file) {
  const mod = await require(path.join(here, "../dist", file))();
  const fn = (name, ret, args = []) => mod.cwrap(name, ret, args);
  const api = {
    configure: fn("sat_configure", null, ["number", "number", "number"]),
    reset: fn("sat_reset", null),
    step: fn("sat_step", "number", ["number"]),
    rows: fn("sat_rows", "number"),
    rowSize: fn("sat_row_size", "number")(),
    offset: fn("sat_row_offset", "number", ["string"]),
    addSensorFault: fn("sat_add_sensor_fault", "number", ["number", "number", "number", "number", "number"]),
    addComponentFault: fn("sat_add_component_fault", "number", ["number", "number", "number", "number", "number"]),
  };
  const count = fn("sat_channel_count", "number")();
  const name = fn("sat_channel_name", "string", ["number"]);
  const lo = fn("sat_channel_lo", "number", ["number"]), hi = fn("sat_channel_hi", "number", ["number"]);
  api.names = Array.from({ length: count }, (_, c) => name(c));
  api.span = api.names.map((_, c) => hi(c) - lo(c));
  api.ch = (n) => api.offset("channels") + api.names.indexOf(n);
  const copyRows = (n) => {
    const base = api.rows() / 8;
    return Array.from({ length: n }, (_, k) => mod.HEAPF64.slice(base + k * api.rowSize, base + (k + 1) * api.rowSize));
  };
  // Advance `seconds`; returns one Float64Array per new second.
  api.run = (seconds) => {
    const out = [];
    for (let left = seconds; left > 0; ) {
      const n = api.step(Math.min(left, 1000));
      out.push(...copyRows(n));
      left -= n;
    }
    return out;
  };
  api.current = () => { api.step(0); return copyRows(1)[0]; };
  const faceArea = fn("sat_face_area", "number", ["number"]), panelArea = fn("sat_panel_area", "number", ["number"]);
  const panelNormal = fn("sat_panel_normal", "number", ["number", "number"]);
  api.geometry = {
    faceArea: Array.from({ length: fn("sat_face_count", "number")() }, (_, f) => faceArea(f)),
    panels: Array.from({ length: fn("sat_panel_count", "number")() }, (_, i) => ({ area: panelArea(i), normal: [0, 1, 2].map((k) => panelNormal(i, k)) })),
  };
  return api;
}

// Sahnenin (web/scene3d.js) uyduyu kurduğu geometri arayüzden geliyor mu: 6U gövde ve hücre sayıları.
function geometry(api, label) {
  const g = api.geometry, [ax, , ay, , az] = g.faceArea;
  const body = [Math.sqrt((ay * az) / ax), Math.sqrt((ax * az) / ay), Math.sqrt((ax * ay) / az)];
  check(g.faceArea.length === 6 && g.panels.length === 4, `${label}: ${g.faceArea.length} yüz, ${g.panels.length} panel`);
  check(body.every((v, k) => Math.abs(v - [0.1, 0.226, 0.366][k]) < 1e-9), `${label}: gövde ${body.map((v) => v.toFixed(4)).join(" × ")} m`);
  const cells = g.panels.map((p) => p.area / 30.18e-4);
  check(cells.every((n, k) => Math.abs(n - [16, 8, 8, 12][k]) < 1e-9), `${label}: hücre sayıları ${cells.map((n) => n.toFixed(3)).join(", ")}`);
  check(JSON.stringify(g.panels.map((p) => p.normal)) === "[[1,0,0],[0,1,0],[0,-1,0],[0,0,1]]", `${label}: panel normalleri ${JSON.stringify(g.panels.map((p) => p.normal))}`);
}

function nominal(api, label) {
  api.configure(1, 10.5, 0.8);
  api.reset();
  const rows = [api.current(), ...api.run(11400)];
  check(rows.length === 11401, `${label}: ${rows.length} satır`);
  const mode = api.ch("fsw.mode"), pl = api.ch("pl.state"), tx = api.ch("com.tx_on");
  const windows = [[500, 800], [6170, 6470]], passes = [[3000, 3600], [8700, 9300]];
  let badMode = 0, badImaging = 0, badTx = 0;
  for (const r of rows) {
    const t = r[0];
    if (r[mode] !== (windows.some(([a, b]) => t > a - 90 && t <= b) ? 1 : 0)) badMode++;
    if ((r[pl] === 2) !== windows.some(([a, b]) => t >= a && t < b)) badImaging++;
    if ((r[tx] === 1) !== passes.some(([a, b]) => t >= a && t < b)) badTx++;
  }
  check(badMode === 0, `${label}: mod çizelgesi ${badMode} satırda farklı`);
  check(badImaging === 0, `${label}: çekim ${badImaging} satırda pencereyle örtüşmüyor`);
  check(badTx === 0, `${label}: verici ${badTx} satırda geçişle örtüşmüyor`);
  const last = rows.at(-1);
  const gen = last[api.offset("data_generated")], down = last[api.offset("data_downlinked")];
  check(gen === 12000 && down === 12000, `${label}: veri dengesi ${gen} / ${down}`);
  const soc = rows.map((r) => r[api.offset("soc_true")]);
  check(Math.min(...soc) > 0.75 && Math.max(...soc) <= 1.0, `${label}: SoC ${Math.min(...soc)}..${Math.max(...soc)}`);
  check(last[api.offset("safe_entries")] === 0, `${label}: nominalde SAFE`);
  return rows;
}

function compareWithNative(api, rows, refPath) {
  const lines = readFileSync(refPath, "utf8").trim().split("\n");
  const header = lines[0].split(",");
  check(lines.length - 1 === rows.length, `referans ${lines.length - 1} satır, wasm ${rows.length}`);
  const flags = new Set(["adcs.sun_valid", "th.heater_on", "pl.state", "fsw.mode", "com.tx_on"]);
  let worst = { rel: 0, name: "-", t: 0 }, flagDiffs = 0;
  for (let k = 0; k < Math.min(rows.length, lines.length - 1); k++) {
    const cells = lines[k + 1].split(",");
    for (let j = 1; j < header.length; j++) {
      const c = api.names.indexOf(header[j]);
      const a = Number(cells[j]), b = rows[k][api.ch(header[j])];
      if (flags.has(header[j])) { if (a !== b) flagDiffs++; continue; }
      const rel = Math.abs(a - b) / api.span[c];  // fark, kanalın tam ölçeğine göre
      if (rel > worst.rel) worst = { rel, name: header[j], t: k };
    }
  }
  check(flagDiffs === 0, `wasm ile yerel derleme arasında ${flagDiffs} bayrak farkı (mod / çekim / verici / ısıtıcı / güneş)`);
  check(worst.rel < 1e-9, `wasm ile yerel derleme farkı büyük: ${worst.name}, t=${worst.t} s, tam ölçeğin ${worst.rel.toExponential(1)}'i`);
  return `yerel derlemeye göre en büyük fark tam ölçeğin ${worst.rel.toExponential(1)}'i (${worst.name}); bayraklar birebir aynı`;
}

const wasm = await load("satood.js");
const asm = await load("satood_asm.js");

let t0 = performance.now();
geometry(wasm, "wasm");
geometry(asm, "asm.js");
const rowsWasm = nominal(wasm, "wasm");
const tWasm = (performance.now() - t0) / 1000;
t0 = performance.now();
const rowsAsm = nominal(asm, "asm.js");
const tAsm = (performance.now() - t0) / 1000;

// wasm ve asm.js aynı kaynaktan, aynı libm ile derlenir: her hücre birebir aynı olmalı.
let asmDiff = 0;
for (let k = 0; k < rowsWasm.length; k++) {
  for (let j = 0; j < wasm.rowSize; j++) if (rowsWasm[k][j] !== rowsAsm[k][j]) asmDiff++;
}
check(asmDiff === 0, `wasm ile asm.js arasında ${asmDiff} hücre farklı`);

const refNote = process.argv[2] ? compareWithNative(wasm, rowsWasm, process.argv[2]) : "referans verilmedi";

// --- demo arıza enjektörü ---
// 1) Batarya termistörü t = 2000 s'de +55 K okumaya başlar (bias, 550 sigma_ref): uydu sağlıklı, FSW SAFE'e girer.
wasm.reset();
wasm.run(2000);
const thBatt = wasm.names.indexOf("th.t_batt");
check(wasm.addSensorFault(thBatt, 0 /* bias */, 550, 2000, -1) > 0, "sensör arızası eklenemedi");
const faulty = wasm.run(200).at(-1);
check(faulty[wasm.ch("fsw.mode")] === 2, `termistör arızası SAFE'e sokmadı (mod ${faulty[wasm.ch("fsw.mode")]})`);
check(faulty[wasm.ch("pl.state")] === 0, "SAFE'te faydalı yük kapanmadı");
check(faulty[wasm.offset("fault_active")] === 1, "fault_active bayrağı 0");
check(faulty[wasm.offset("temp_true") + 6] < 30, "gerçek batarya sıcaklığı sağlıklı kalmalıydı");
// FSW ve faydalı yük kanalları arıza fazından (P50) sonra yazılır: sensör arızası kabul edilmez.
check(wasm.addSensorFault(wasm.names.indexOf("pl.detector_temp"), 0, 5, 0, -1) === -1, "pl.detector_temp arızası reddedilmeliydi");
check(wasm.addSensorFault(wasm.names.indexOf("fsw.mode"), 0, 5, 0, -1) === -1, "fsw.mode arızası reddedilmeliydi");

// 2) Takılı sensör: değer arıza anındaki okumada donar.
wasm.reset();
wasm.run(100);
wasm.addSensorFault(wasm.names.indexOf("eps.bus_voltage"), 2 /* stuck */, 0, 100, -1);
const stuck = wasm.run(300).map((r) => r[wasm.ch("eps.bus_voltage")]);
check(new Set(stuck.slice(1)).size === 1, "takılı sensör değeri değişti");

// 3) Bileşen arızası: açılır dizinin verimi yarıya iner (C1) -> çekilen güç yarıya iner.
wasm.reset();
wasm.run(300);
const dep = wasm.offset("panel_power") + 3;
const mean = (a) => a.reduce((x, y) => x + y, 0) / a.length;
const before = mean(wasm.run(60).map((r) => r[dep]));
wasm.addComponentFault(0 /* panel verimi */, 3 /* açılır dizi */, 0.5, 360, -1);
const after = mean(wasm.run(60).slice(5).map((r) => r[dep]));
check(Math.abs(after / before - 0.5) < 0.03, `panel bozulması gücü yarıya indirmedi: ${before.toFixed(2)} -> ${after.toFixed(2)} W`);

if (errors.length) {
  console.error("WEB DUMAN TESTİ BAŞARISIZ:\n  - " + errors.join("\n  - "));
  process.exit(1);
}
console.log(`web duman testi OK — wasm: 11 400 s ${tWasm.toFixed(2)} s'de (${Math.round(11400 / tWasm)}× gerçek zaman), ` +
            `asm.js ${tAsm.toFixed(2)} s (${Math.round(11400 / tAsm)}×); wasm = asm.js bit-aynı\n  ${refNote}\n` +
            `  demo arızalar: termistör → SAFE ✓, takılı sensör ✓, panel bozulması ${before.toFixed(1)} → ${after.toFixed(1)} W ✓`);
