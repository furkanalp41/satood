/* SatOOD canlı simülatör — sayfa mantığı.
   Çekirdek: web/dist/satood.js (sim/models + Spacecraft zamanlayıcısı, WebAssembly). Bu dosya yalnız çizer ve
   denetler: her saniye için bir satır (telemetri çerçevesi + gerçek durum) alır, grafiklere ve görünümlere basar. */
"use strict";
(() => {
  const BASE = typeof window.SATOOD_BASE === "string" ? window.SATOOD_BASE : "dist/";
  const $ = (id) => document.getElementById(id);
  const TR = "tr-TR";
  const fmt = (v, digits = 2) => (Number.isFinite(v) ? v.toLocaleString(TR, { minimumFractionDigits: digits, maximumFractionDigits: digits }) : "—");
  const clock = (t) => {
    const s = Math.max(0, Math.round(t));
    const p = (n) => String(n).padStart(2, "0");
    return `T+${p(Math.floor(s / 3600))}:${p(Math.floor((s % 3600) / 60))}:${p(s % 60)}`;
  };
  const DEG = 180 / Math.PI;
  const ORBIT_PERIOD = 5670; // s, düğüm aralığı (500 km)

  // ------------------------------------------------------------------ çekirdeğin yüklenmesi
  function loadScript(src) {
    return new Promise((resolve, reject) => {
      const s = document.createElement("script");
      s.src = src;
      s.onload = resolve;
      s.onerror = () => reject(new Error("yüklenemedi: " + src));
      document.head.appendChild(s);
    });
  }
  async function loadEngine() {
    try {
      if (typeof window.createSatood !== "function") await loadScript(BASE + "satood.js");
      return { mod: await window.createSatood(), name: "WebAssembly" };
    } catch (err) {
      // WebAssembly engellenmişse (içerik güvenlik politikası, eski tarayıcı) saf JavaScript derlemesi.
      console.warn("WebAssembly kullanılamadı, JavaScript derlemesine geçiliyor:", err);
      if (typeof window.createSatoodAsm !== "function") await loadScript(BASE + "satood_asm.js");
      return { mod: await window.createSatoodAsm(), name: "JavaScript (WebAssembly yerine)" };
    }
  }

  function bind(mod) {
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
      removeFault: fn("sat_remove_fault", null, ["number"]),
      clearFaults: fn("sat_clear_faults", null),
    };
    const count = fn("sat_channel_count", "number")();
    const name = fn("sat_channel_name", "string", ["number"]);
    const unit = fn("sat_channel_unit", "string", ["number"]);
    const lo = fn("sat_channel_lo", "number", ["number"]);
    const hi = fn("sat_channel_hi", "number", ["number"]);
    const sigma = fn("sat_channel_sigma", "number", ["number"]);
    api.channels = Array.from({ length: count }, (_, c) => ({ name: name(c), unit: unit(c), lo: lo(c), hi: hi(c), sigma: sigma(c) }));
    api.index = Object.fromEntries(api.channels.map((c, i) => [c.name, i]));
    return api;
  }

  // ------------------------------------------------------------------ durum
  let mod, api, RS, O; // modül, arayüz, satır boyu, alan ofsetleri
  const CAP = 6 * 3600; // geçmiş: son 6 saat (satır/saniye)
  let hist, len = 0;
  let running = true, speed = 60, acc = 0, lastFrame = 0;
  let windowSec = 5700, activeTab = "adcs";
  let hover = null; // { i } geçmiş indeksi
  let dirty = true;
  const eclipseBins = new Uint8Array(360); // 0 bilinmiyor, 1 güneş, 2 tutulma
  const activeFaults = []; // { ids, text, t0 }

  const ch = (name) => O.channels + api.index[name];
  const at = (i, off) => hist[i * RS + off];
  const last = (off) => at(len - 1, off);

  function pushRows(n) {
    if (n <= 0) return;
    if (len + n > CAP) {
      const drop = Math.max(n, CAP >> 2);
      hist.copyWithin(0, drop * RS, len * RS);
      len -= drop;
      if (hover) hover = null;
    }
    const base = api.rows() >> 3;
    hist.set(mod.HEAPF64.subarray(base, base + n * RS), len * RS);
    for (let k = 0; k < n; k++) markEclipse(len + k);
    len += n;
    dirty = true;
  }
  function advance(seconds) {
    while (seconds > 0) {
      const n = api.step(Math.min(seconds, 600));
      pushRows(n);
      seconds -= n;
    }
  }
  function restart() {
    const seed = Math.max(0, Math.floor(Number($("inp-seed").value) || 0));
    api.configure(seed, Number($("sel-ltan").value), 0.8);
    api.reset();
    len = 0;
    hover = null;
    eclipseBins.fill(0);
    activeFaults.length = 0;
    renderFaultList();
    api.step(0);
    pushRows(1);
    advance(1500); // sayfa dolu açılsın: ilk dönüş ve ilk görüntüleme penceresi görünür
    acc = 0;
  }

  // ------------------------------------------------------------------ küçük vektör yardımcıları
  const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
  const norm = (a) => { const n = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / n, a[1] / n, a[2] / n]; };
  const vec = (i, off) => [at(i, off), at(i, off + 1), at(i, off + 2)];
  // q (skaler önce) gövde -> eylemsiz: v_i = q ⊗ v_b ⊗ q*
  function toInertial(q, v) {
    const [w, x, y, z] = q;
    const t = [2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])];
    return [v[0] + w * t[0] + (y * t[2] - z * t[1]), v[1] + w * t[1] + (z * t[0] - x * t[2]), v[2] + w * t[2] + (x * t[1] - y * t[0])];
  }
  // Yörünge düzlemi tabanı: n̂ çıkan düğüm, ĥ normal, m̂ = ĥ × n̂.
  function orbitBasis(i) {
    const r = vec(i, O.r_eci), v = vec(i, O.v_eci);
    const h = norm(cross(r, v));
    let n = cross([0, 0, 1], h);
    n = Math.hypot(...n) > 1e-9 ? norm(n) : [1, 0, 0];
    return { r, v, h, n, m: cross(h, n) };
  }
  function markEclipse(i) {
    const b = orbitBasis(i);
    const u = Math.atan2(dot(b.r, b.m), dot(b.r, b.n));
    const bin = ((Math.round(u * DEG) % 360) + 360) % 360;
    eclipseBins[bin] = at(i, O.eclipse) > 0.5 ? 2 : 1;
  }

  // ------------------------------------------------------------------ tema renkleri
  let C = {};
  function readColors() {
    const s = getComputedStyle(document.documentElement);
    const g = (n) => s.getPropertyValue(n).trim();
    C = {
      surface: g("--surface"), surface2: g("--surface-2"), ink: g("--ink"), ink2: g("--ink-2"), muted: g("--muted"),
      hairline: g("--hairline"), axis: g("--axis"), accent: g("--accent"),
      series: [1, 2, 3, 4, 5, 6].map((k) => g(`--series-${k}`)),
      good: g("--good"), warning: g("--warning"), critical: g("--critical"),
      eclipse: g("--eclipse-band"), fault: g("--fault-band"),
      satBody: g("--sat-body"), satCell: g("--sat-cell"), satEdge: g("--sat-edge"), earth: g("--earth"), sun: g("--sun"),
      mono: g("--font-mono"), ui: g("--font-ui"),
    };
  }
  function shade(hex, k) {
    const m = /^#?([0-9a-f]{6})$/i.exec(hex);
    if (!m) return hex;
    const n = parseInt(m[1], 16);
    const f = (c) => Math.max(0, Math.min(255, Math.round(c * k)));
    return `rgb(${f(n >> 16)}, ${f((n >> 8) & 255)}, ${f(n & 255)})`;
  }

  // ------------------------------------------------------------------ canvas yardımcıları
  function fit(canvas) {
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = canvas.clientWidth, h = canvas.clientHeight;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr);
      canvas.height = Math.round(h * dpr);
    }
    const ctx = canvas.getContext("2d");
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    return { ctx, w, h };
  }
  function niceTicks(lo, hi, target = 4) {
    const span = hi - lo || 1;
    const raw = span / target;
    const mag = Math.pow(10, Math.floor(Math.log10(raw)));
    const step = [1, 2, 2.5, 5, 10].map((m) => m * mag).find((s) => span / s <= target + 1) || 10 * mag;
    const ticks = [];
    for (let v = Math.ceil(lo / step) * step; v <= hi + step * 1e-9; v += step) ticks.push(Math.abs(v) < step * 1e-9 ? 0 : v);
    return { ticks, step };
  }
  function timeTicks(t0, t1) {
    const span = t1 - t0;
    const step = [60, 120, 300, 600, 900, 1800, 3600, 7200].find((s) => span / s <= 6) || 14400;
    const ticks = [];
    for (let t = Math.ceil(t0 / step) * step; t <= t1; t += step) ticks.push(t);
    return ticks;
  }
  const hhmm = (t) => `${Math.floor(t / 3600)}:${String(Math.floor((t % 3600) / 60)).padStart(2, "0")}`;

  function viewRange() {
    const i1 = len - 1;
    const i0 = windowSec > 0 ? Math.max(0, i1 - windowSec) : 0;
    return { i0, i1, t0: at(i0, 0), t1: Math.max(at(i1, 0), at(i0, 0) + 60) };
  }
  // [i0, i1] içinde `off` alanının 1 olduğu aralıkları boyar (tutulma, arıza).
  function bands(ctx, off, view, x, y0, h, color) {
    ctx.fillStyle = color;
    let start = -1;
    for (let i = view.i0; i <= view.i1 + 1; i++) {
      const on = i <= view.i1 && at(i, off) > 0.5;
      if (on && start < 0) start = i;
      if (!on && start >= 0) {
        ctx.fillRect(x(at(start, 0)), y0, Math.max(1, x(at(i - 1, 0)) - x(at(start, 0))), h);
        start = -1;
      }
    }
  }

  // ------------------------------------------------------------------ çizgi grafiği
  const charts = [];
  class LineChart {
    constructor(parent, spec) {
      this.spec = spec;
      this.root = document.createElement("div");
      this.root.className = "chart";
      const title = document.createElement("div");
      title.className = "chart-title";
      const b = document.createElement("b");
      b.textContent = spec.title;
      const u = document.createElement("span");
      u.textContent = spec.note ? `${spec.unit} · ${spec.note}` : spec.unit;
      title.append(b, u);
      this.canvas = document.createElement("canvas");
      this.canvas.tabIndex = 0;
      this.canvas.setAttribute("role", "img");
      this.canvas.setAttribute("aria-label", `${spec.title} (${spec.unit}); seriler: ${spec.series.map((s) => s.label).join(", ")}. Değerler aşağıdaki telemetri tablosunda da var.`);
      this.legend = document.createElement("div");
      this.legend.className = "legend";
      this.values = spec.series.map((s, k) => {
        const item = document.createElement("span");
        const key = document.createElement("i");
        key.style.background = `var(--series-${(s.slot ?? k) + 1})`;
        const label = document.createElement("span");
        label.textContent = s.label;
        const val = document.createElement("b");
        item.append(key, label, val);
        this.legend.append(item);
        return val;
      });
      this.tip = document.createElement("div");
      this.tip.className = "tooltip";
      this.tip.hidden = true;
      this.root.append(title, this.canvas, this.legend, this.tip);
      parent.append(this.root);
      attachHover(this);
    }
    value(i, s) { return at(i, s.off) * (s.scale ?? 1); }
    draw(view) {
      const { ctx, w, h } = fit(this.canvas);
      const L = 46, R = 8, T = 6, B = 18;
      const pw = w - L - R, ph = h - T - B;
      this.geom = { L, pw, view };
      ctx.clearRect(0, 0, w, h);
      // y aralığı: penceredeki veriden
      let lo = Infinity, hi = -Infinity;
      for (const s of this.spec.series) {
        for (let i = view.i0; i <= view.i1; i++) {
          const v = this.value(i, s);
          if (v < lo) lo = v;
          if (v > hi) hi = v;
        }
      }
      if (this.spec.min !== undefined) lo = Math.min(lo, this.spec.min);
      if (this.spec.max !== undefined) hi = Math.max(hi, this.spec.max);
      if (!(hi > lo)) { hi = lo + 1; lo -= 1; }
      const pad = (hi - lo) * 0.08;
      if (this.spec.min === undefined || lo < this.spec.min) lo -= pad;
      hi += pad;
      const x = (t) => L + ((t - view.t0) / (view.t1 - view.t0)) * pw;
      const y = (v) => T + (1 - (v - lo) / (hi - lo)) * ph;
      // bağlam bantları: tutulma (nötr), arıza (durum rengi)
      bands(ctx, O.eclipse, view, x, T, ph, C.eclipse);
      bands(ctx, O.fault_active, view, x, T, ph, C.fault);
      // ızgara ve eksen yazıları
      ctx.font = `11px ${C.mono}`;
      ctx.textBaseline = "middle";
      ctx.textAlign = "right";
      const { ticks, step } = niceTicks(lo, hi);
      const digits = Math.max(0, Math.min(4, -Math.floor(Math.log10(step) + 1e-9) + (String(step / Math.pow(10, Math.floor(Math.log10(step)))).includes(".") ? 1 : 0)));
      for (const v of ticks) {
        ctx.strokeStyle = v === 0 ? C.axis : C.hairline;
        ctx.lineWidth = 1;
        ctx.beginPath();
        ctx.moveTo(L, Math.round(y(v)) + 0.5);
        ctx.lineTo(L + pw, Math.round(y(v)) + 0.5);
        ctx.stroke();
        ctx.fillStyle = C.muted;
        ctx.fillText(fmt(v, digits), L - 6, y(v));
      }
      ctx.textAlign = "center";
      ctx.textBaseline = "top";
      for (const t of timeTicks(view.t0, view.t1)) {
        if (x(t) < L + 12 || x(t) > L + pw - 12) continue;
        ctx.fillStyle = C.muted;
        ctx.fillText(hhmm(t), x(t), T + ph + 5);
      }
      ctx.strokeStyle = C.axis;
      ctx.beginPath();
      ctx.moveTo(L, T + ph + 0.5);
      ctx.lineTo(L + pw, T + ph + 0.5);
      ctx.stroke();
      // seriler: piksel sütunu başına min–max (her örnek çizilmez, hiçbir tepe kaybolmaz)
      ctx.save();
      ctx.beginPath();
      ctx.rect(L, T, pw, ph);
      ctx.clip();
      ctx.lineWidth = 2;
      ctx.lineJoin = "round";
      ctx.lineCap = "round";
      const n = view.i1 - view.i0 + 1;
      const perPx = n / pw;
      this.spec.series.forEach((s, k) => {
        ctx.strokeStyle = C.series[s.slot ?? k];
        ctx.beginPath();
        if (perPx <= 1.5) {
          for (let i = view.i0; i <= view.i1; i++) {
            const px = x(at(i, 0)), py = y(this.value(i, s));
            if (i === view.i0) ctx.moveTo(px, py); else ctx.lineTo(px, py);
          }
        } else {
          let col = -1, mn = 0, mx = 0, first = true;
          const flush = () => {
            if (col < 0) return;
            if (first) { ctx.moveTo(L + col, y(mn)); first = false; } else ctx.lineTo(L + col, y(mn));
            if (mx !== mn) ctx.lineTo(L + col, y(mx));
          };
          for (let i = view.i0; i <= view.i1; i++) {
            const c = Math.floor(x(at(i, 0)) - L);
            const v = this.value(i, s);
            if (c !== col) { flush(); col = c; mn = mx = v; } else { if (v < mn) mn = v; if (v > mx) mx = v; }
          }
          flush();
        }
        ctx.stroke();
      });
      ctx.restore();
      // artı imleci ve seri işaretleri
      const hi_i = hover && hover.i >= view.i0 && hover.i <= view.i1 ? hover.i : null;
      if (hi_i !== null) {
        const px = Math.round(x(at(hi_i, 0))) + 0.5;
        ctx.strokeStyle = C.axis;
        ctx.lineWidth = 1;
        ctx.beginPath();
        ctx.moveTo(px, T);
        ctx.lineTo(px, T + ph);
        ctx.stroke();
        this.spec.series.forEach((s, k) => {
          ctx.beginPath();
          ctx.arc(px, y(this.value(hi_i, s)), 4, 0, 2 * Math.PI);
          ctx.fillStyle = C.series[s.slot ?? k];
          ctx.fill();
          ctx.lineWidth = 2;
          ctx.strokeStyle = C.surface;
          ctx.stroke();
        });
      }
      // gösterge değerleri: imleç varsa o an, yoksa son örnek
      const idx = hi_i ?? view.i1;
      this.spec.series.forEach((s, k) => { this.values[k].textContent = fmt(this.value(idx, s), this.spec.digits ?? 2); });
    }
    tooltipRows(i) {
      return this.spec.series.map((s, k) => ({ color: `var(--series-${(s.slot ?? k) + 1})`, value: fmt(this.value(i, s), this.spec.digits ?? 2), label: s.label }));
    }
  }

  // ------------------------------------------------------------------ durum zaman çizelgesi
  class Timeline {
    constructor(parent) {
      this.root = parent;
      this.rows = [
        { label: "FSW modu", off: () => ch("fsw.mode"), states: { 1: ["series", 0, "Görüntüleme (nadir)"], 2: ["warning", 0, "SAFE"] }, names: ["Güneş yönelimi", "Görüntüleme", "SAFE"] },
        { label: "Faydalı yük", off: () => ch("pl.state"), states: { 2: ["series", 0, "Çekim"] }, names: ["Kapalı", "Bekleme", "Çekim"] },
        { label: "Verici", off: () => ch("com.tx_on"), states: { 1: ["series", 2, "Verici açık"] }, names: ["Kapalı", "Açık"] },
        { label: "Isıtıcı", off: () => ch("th.heater_on"), states: { 1: ["series", 1, "Isıtıcı açık"] }, names: ["Kapalı", "Açık"] },
        { label: "Tutulma", off: () => O.eclipse, states: { 1: ["ink2", 0, "Tutulma"] }, names: ["Güneşte", "Tutulmada"] },
        { label: "Arıza", off: () => O.fault_active, states: { 1: ["critical", 0, "Arıza etkin"] }, names: ["Yok", "Etkin"] },
      ];
      const title = document.createElement("div");
      title.className = "chart-title";
      const b = document.createElement("b");
      b.textContent = "Görev zaman çizelgesi";
      const u = document.createElement("span");
      u.textContent = "durumlar · grafiklerle aynı pencere";
      title.append(b, u);
      this.canvas = document.createElement("canvas");
      this.canvas.tabIndex = 0;
      this.canvas.setAttribute("role", "img");
      this.canvas.setAttribute("aria-label", "Zaman çizelgesi: uçuş yazılımı modu, faydalı yük, verici, ısıtıcı, tutulma ve arıza durumları");
      this.legend = document.createElement("div");
      this.legend.className = "legend";
      const chips = [["--series-1", "Görüntüleme / çekim"], ["--warning", "SAFE"], ["--series-3", "Verici açık"], ["--series-2", "Isıtıcı açık"], ["--ink-2", "Tutulma"], ["--critical", "Arıza etkin"]];
      for (const [color, text] of chips) {
        const item = document.createElement("span");
        const key = document.createElement("i");
        key.className = "box";
        key.style.background = `var(${color})`;
        const label = document.createElement("span");
        label.textContent = text;
        item.append(key, label);
        this.legend.append(item);
      }
      this.tip = document.createElement("div");
      this.tip.className = "tooltip";
      this.tip.hidden = true;
      this.root.append(title, this.canvas, this.legend, this.tip);
      attachHover(this);
    }
    color(spec) { return spec[0] === "series" ? C.series[spec[1]] : spec[0] === "warning" ? C.warning : spec[0] === "critical" ? C.critical : C.ink2; }
    draw(view) {
      const { ctx, w, h } = fit(this.canvas);
      const L = 78, R = 8, T = 4, B = 18;
      const pw = w - L - R, ph = h - T - B;
      this.geom = { L, pw, view };
      ctx.clearRect(0, 0, w, h);
      const x = (t) => L + ((t - view.t0) / (view.t1 - view.t0)) * pw;
      const rowH = ph / this.rows.length, barH = Math.min(10, rowH - 6);
      ctx.font = `11.5px ${C.ui}`;
      ctx.textBaseline = "middle";
      this.rows.forEach((row, k) => {
        const yc = T + rowH * (k + 0.5);
        ctx.fillStyle = C.ink2;
        ctx.textAlign = "left";
        ctx.fillText(row.label, 0, yc);
        ctx.fillStyle = C.surface2;
        ctx.fillRect(L, yc - barH / 2, pw, barH);
        const off = row.off();
        let start = view.i0, cur = at(view.i0, off);
        for (let i = view.i0 + 1; i <= view.i1 + 1; i++) {
          const v = i <= view.i1 ? at(i, off) : NaN;
          if (v !== cur) {
            const spec = row.states[Math.round(cur)];
            if (spec) {
              ctx.fillStyle = this.color(spec);
              const x0 = x(at(start, 0)), x1 = x(at(Math.min(i, view.i1), 0));
              ctx.fillRect(x0, yc - barH / 2, Math.max(1.5, x1 - x0), barH);
            }
            start = i;
            cur = v;
          }
        }
      });
      ctx.font = `11px ${C.mono}`;
      ctx.textAlign = "center";
      ctx.textBaseline = "top";
      ctx.fillStyle = C.muted;
      for (const t of timeTicks(view.t0, view.t1)) {
        if (x(t) < L + 12 || x(t) > L + pw - 12) continue;
        ctx.fillText(hhmm(t), x(t), T + ph + 5);
      }
      if (hover && hover.i >= view.i0 && hover.i <= view.i1) {
        const px = Math.round(x(at(hover.i, 0))) + 0.5;
        ctx.strokeStyle = C.axis;
        ctx.lineWidth = 1;
        ctx.beginPath();
        ctx.moveTo(px, T);
        ctx.lineTo(px, T + ph);
        ctx.stroke();
      }
    }
    tooltipRows(i) {
      return this.rows.map((row) => {
        const v = Math.round(at(i, row.off()));
        const spec = row.states[v];
        return { color: spec ? this.color(spec) : "var(--surface-2)", value: row.names[v] ?? String(v), label: row.label };
      });
    }
  }

  // ------------------------------------------------------------------ imleç (bütün grafiklerde ortak zaman)
  function attachHover(chart) {
    const canvas = chart.canvas;
    const pick = (clientX) => {
      const g = chart.geom;
      if (!g) return null;
      const rect = canvas.getBoundingClientRect();
      const frac = (clientX - rect.left - g.L) / g.pw;
      if (frac < 0 || frac > 1) return null;
      const t = g.view.t0 + frac * (g.view.t1 - g.view.t0);
      return Math.max(g.view.i0, Math.min(g.view.i1, g.view.i0 + Math.round(t - at(g.view.i0, 0))));
    };
    const show = (i, clientX) => {
      hover = { i };
      dirty = true;
      const tip = chart.tip;
      tip.replaceChildren();
      const head = document.createElement("div");
      head.className = "t";
      head.textContent = clock(at(i, 0));
      tip.append(head);
      for (const row of chart.tooltipRows(i)) {
        const key = document.createElement("i");
        key.style.background = row.color;
        const val = document.createElement("b");
        val.textContent = row.value;
        const label = document.createElement("span");
        label.textContent = row.label;
        tip.append(key, val, label);
      }
      tip.hidden = false;
      const rootRect = chart.root.getBoundingClientRect(), cRect = canvas.getBoundingClientRect();
      const px = clientX - rootRect.left;
      const flip = px > rootRect.width / 2;
      tip.style.top = `${cRect.top - rootRect.top + 4}px`;
      tip.style.left = flip ? "" : `${px + 12}px`;
      tip.style.right = flip ? `${rootRect.width - px + 12}px` : "";
    };
    const hide = () => { hover = null; chart.tip.hidden = true; dirty = true; };
    canvas.addEventListener("pointermove", (e) => { const i = pick(e.clientX); if (i === null) hide(); else show(i, e.clientX); });
    canvas.addEventListener("pointerleave", hide);
    canvas.addEventListener("blur", hide);
    canvas.addEventListener("keydown", (e) => {
      if (e.key !== "ArrowLeft" && e.key !== "ArrowRight") return;
      e.preventDefault();
      const g = chart.geom;
      if (!g) return;
      const stepBy = Math.max(1, Math.round((g.view.i1 - g.view.i0) / 100)) * (e.key === "ArrowLeft" ? -1 : 1);
      const i = Math.max(g.view.i0, Math.min(g.view.i1, (hover ? hover.i : g.view.i1) + stepBy));
      const rect = canvas.getBoundingClientRect();
      show(i, rect.left + g.L + ((at(i, 0) - g.view.t0) / (g.view.t1 - g.view.t0)) * g.pw);
    });
  }

  // ------------------------------------------------------------------ grafik sekmeleri
  function buildCharts() {
    const root = $("charts");
    root.replaceChildren();
    charts.length = 0;
    const add = (spec) => charts.push(new LineChart(root, spec));
    const c = (name) => ch(name);
    if (activeTab === "adcs") {
      add({ title: "Yönelim hatası", unit: "derece", note: "gerçek: hedefe göre; kestirim: uçuş yazılımının gördüğü", digits: 2, min: 0,
            series: [{ label: "gerçek", off: O.true_att_err, scale: DEG }, { label: "kestirilen (adcs.att_err)", off: c("adcs.att_err"), scale: DEG }] });
      add({ title: "Jiroskop", unit: "derece/s", digits: 3,
            series: [{ label: "x", off: c("adcs.gyro_x"), scale: DEG }, { label: "y", off: c("adcs.gyro_y"), scale: DEG }, { label: "z", off: c("adcs.gyro_z"), scale: DEG }] });
      add({ title: "Reaksiyon tekeri hızları", unit: "rad/s", digits: 0,
            series: [{ label: "teker 1", off: c("adcs.rw1_speed") }, { label: "teker 2", off: c("adcs.rw2_speed") }, { label: "teker 3", off: c("adcs.rw3_speed") }] });
    } else if (activeTab === "eps") {
      add({ title: "Güneş paneli akımları", unit: "A", digits: 2, min: 0,
            series: [{ label: "+X", off: c("eps.sa_px_current") }, { label: "+Y", off: c("eps.sa_py_current") }, { label: "−Y", off: c("eps.sa_my_current") }, { label: "açılır dizi", off: c("eps.sa_dep_current") }] });
      add({ title: "Batarya ve yük akımı", unit: "A", note: "batarya: + şarj", digits: 2,
            series: [{ label: "batarya", off: c("eps.batt_current") }, { label: "toplam yük", off: c("eps.load_current") }] });
      add({ title: "Şarj durumu", unit: "%", note: "tahmin: coulomb sayacı", digits: 1,
            series: [{ label: "gerçek", off: O.soc_true, scale: 100 }, { label: "tahmin (eps.batt_soc_est)", off: c("eps.batt_soc_est"), scale: 100 }] });
    } else if (activeTab === "thermal") {
      add({ title: "İç düğüm sıcaklıkları", unit: "°C", note: "ölçülen", digits: 1,
            series: [{ label: "batarya", off: c("th.t_batt") }, { label: "OBC", off: c("th.t_obc") }, { label: "faydalı yük", off: c("th.t_payload") }, { label: "teker grubu", off: c("th.t_rw") }] });
      add({ title: "Dış yüz sıcaklıkları", unit: "°C", note: "ölçülen", digits: 1,
            series: [{ label: "+X", off: c("th.t_px") }, { label: "−X", off: c("th.t_mx") }, { label: "+Y", off: c("th.t_py") }, { label: "−Y", off: c("th.t_my") }, { label: "+Z", off: c("th.t_pz") }, { label: "−Z", off: c("th.t_mz") }] });
      add({ title: "Batarya sıcaklığı: gerçek ve ölçülen", unit: "°C", note: "sensör arızası ikisini ayırır", digits: 1,
            series: [{ label: "gerçek", off: O.temp_true + 6 }, { label: "ölçülen (th.t_batt)", off: c("th.t_batt") }] });
    } else {
      add({ title: "Veri tamponu", unit: "Mbit", digits: 0, min: 0, series: [{ label: "depolanan", off: O.buffer_mbit }] });
      add({ title: "Yük güçleri", unit: "W", digits: 2, min: 0,
            series: [{ label: "faydalı yük", off: O.load_power + 3 }, { label: "iletişim", off: O.load_power + 4 }, { label: "ısıtıcı", off: O.load_power + 2 }, { label: "ADCS", off: O.load_power + 1 }] });
      add({ title: "Dedektör sıcaklığı", unit: "°C", digits: 1, series: [{ label: "pl.detector_temp", off: c("pl.detector_temp") }] });
    }
    dirty = true;
  }

  // ------------------------------------------------------------------ uydu görünümü
  const HX = 0.05, HY = 0.113, HZ = 0.183, WING = 0.3; // 6U gövde yarı boyutları ve açılır kanat uzunluğu (m)
  const YAW = (-28 * Math.PI) / 180, PITCH = (14 * Math.PI) / 180;
  function camera(l) {
    // LVLH (x hız, y −normal, z nadir) -> kamera (sağ, yukarı, izleyiciye): önce taban, sonra yalpa ve yunuslama
    let cx = l[0], cy = -l[2], cz = l[1];
    const c1 = Math.cos(YAW), s1 = Math.sin(YAW);
    [cx, cz] = [c1 * cx + s1 * cz, -s1 * cx + c1 * cz];
    const c2 = Math.cos(PITCH), s2 = Math.sin(PITCH);
    [cy, cz] = [c2 * cy - s2 * cz, s2 * cy + c2 * cz];
    return [cx, cy, cz];
  }
  function drawSat() {
    const canvas = $("sat");
    const { ctx, w, h } = fit(canvas);
    ctx.clearRect(0, 0, w, h);
    const i = len - 1;
    const b = orbitBasis(i);
    const zL = norm(b.r.map((v) => -v)), yL = b.h.map((v) => -v), xL = cross(yL, zL);
    const lvlh = (v) => [dot(v, xL), dot(v, yL), dot(v, zL)];
    const q = [at(i, O.q_b_i), at(i, O.q_b_i + 1), at(i, O.q_b_i + 2), at(i, O.q_b_i + 3)];
    const sunI = vec(i, O.sun_eci), eclipse = at(i, O.eclipse) > 0.5;
    const scale = Math.min(w, h) / 1.3, cx0 = w / 2, cy0 = h * 0.44;
    const project = (c) => [cx0 + scale * c[0], cy0 - scale * c[1]];
    const body = (p) => camera(lvlh(toInertial(q, p)));

    // Dünya: nadir yönünde büyük bir disk (ufuk eğrisi)
    const earth = camera([0, 0, 1]);
    const [ex, ey] = project(earth.map((v) => v * 3.05));
    ctx.fillStyle = C.earth;
    ctx.beginPath();
    ctx.arc(ex, ey, scale * 2.55, 0, 2 * Math.PI);
    ctx.fill();
    ctx.font = `11.5px ${C.ui}`;
    ctx.fillStyle = C.ink2;
    ctx.textAlign = "left";
    ctx.textBaseline = "bottom";
    ctx.fillText("Dünya (nadir)", 8, h - 6);

    // gövde yüzleri + açılır kanatlar; izleyiciye uzak olandan yakına boyanır
    const V = (sx, sy, sz) => [sx * HX, sy * HY, sz * HZ];
    const faces = [
      { n: [1, 0, 0], pts: [V(1, -1, -1), V(1, 1, -1), V(1, 1, 1), V(1, -1, 1)], cell: true },
      { n: [-1, 0, 0], pts: [V(-1, -1, -1), V(-1, -1, 1), V(-1, 1, 1), V(-1, 1, -1)] },
      { n: [0, 1, 0], pts: [V(-1, 1, -1), V(-1, 1, 1), V(1, 1, 1), V(1, 1, -1)], cell: true },
      { n: [0, -1, 0], pts: [V(-1, -1, -1), V(1, -1, -1), V(1, -1, 1), V(-1, -1, 1)], cell: true },
      { n: [0, 0, 1], pts: [V(-1, -1, 1), V(1, -1, 1), V(1, 1, 1), V(-1, 1, 1)] },
      { n: [0, 0, -1], pts: [V(-1, -1, -1), V(-1, 1, -1), V(1, 1, -1), V(1, -1, -1)], lens: true },
      { n: [0, 0, 1], pts: [[-HX, HY, HZ], [HX, HY, HZ], [HX, HY + WING, HZ], [-HX, HY + WING, HZ]], wing: true },
      { n: [0, 0, 1], pts: [[-HX, -HY - WING, HZ], [HX, -HY - WING, HZ], [HX, -HY, HZ], [-HX, -HY, HZ]], wing: true },
    ];
    const sunB = (() => { // güneş yönü, gövde çerçevesinde (aydınlatma için): v_b = q* ⊗ v_i ⊗ q
      const qc = [q[0], -q[1], -q[2], -q[3]];
      return toInertial(qc, sunI);
    })();
    for (const f of faces) {
      f.cam = f.pts.map(body);
      f.depth = f.cam.reduce((s, p) => s + p[2], 0) / f.cam.length;
      const nc = body(f.n), origin = body([0, 0, 0]);
      f.facing = nc[2] - origin[2] > 0; // normal izleyiciye bakıyor mu
      f.light = eclipse ? 0.72 : 0.6 + 0.4 * Math.max(0, dot(f.n, sunB) * (f.wing && !f.facing ? -1 : 1));
    }
    faces.sort((a, b2) => a.depth - b2.depth);
    for (const f of faces) {
      if (!f.wing && !f.facing) continue; // gövdenin arka yüzleri görünmez
      const pts = f.cam.map(project);
      const poly = (p, k = 1) => {
        const mx = p.reduce((s, q2) => s + q2[0], 0) / p.length, my = p.reduce((s, q2) => s + q2[1], 0) / p.length;
        ctx.beginPath();
        p.forEach(([px, py], j) => { const X = mx + (px - mx) * k, Y = my + (py - my) * k; if (j) ctx.lineTo(X, Y); else ctx.moveTo(X, Y); });
        ctx.closePath();
      };
      const cellSide = f.wing ? f.facing : f.cell;
      poly(pts);
      ctx.fillStyle = shade(f.wing && cellSide ? C.satCell : C.satBody, f.light);
      ctx.fill();
      ctx.strokeStyle = C.satEdge;
      ctx.lineWidth = 1;
      ctx.stroke();
      if (f.cell) {
        poly(pts, 0.84);
        ctx.fillStyle = shade(C.satCell, f.light);
        ctx.fill();
      }
      if (f.lens) {
        const mx = pts.reduce((s, p) => s + p[0], 0) / 4, my = pts.reduce((s, p) => s + p[1], 0) / 4;
        ctx.beginPath();
        ctx.arc(mx, my, Math.max(2.5, scale * 0.022), 0, 2 * Math.PI);
        ctx.fillStyle = C.series[0];
        ctx.fill();
      }
    }
    // oklar: güneş yönü ve kamera ekseni
    const arrow = (dirCam, length, color, label, dashed) => {
      const n = Math.hypot(dirCam[0], dirCam[1]) || 1e-9;
      const ux = dirCam[0] / n, uy = dirCam[1] / n;
      const planar = n / Math.hypot(...dirCam); // ekrana dik bileşen büyükse ok kısalır
      const r0 = scale * 0.42, r1 = r0 + scale * length * Math.max(0.25, planar);
      const x0 = cx0 + ux * r0, y0 = cy0 - uy * r0, x1 = cx0 + ux * r1, y1 = cy0 - uy * r1;
      ctx.strokeStyle = color;
      ctx.fillStyle = color;
      ctx.lineWidth = 2;
      ctx.setLineDash(dashed ? [4, 4] : []);
      ctx.beginPath();
      ctx.moveTo(x0, y0);
      ctx.lineTo(x1, y1);
      ctx.stroke();
      ctx.setLineDash([]);
      ctx.beginPath();
      ctx.moveTo(x1 + ux * 7, y1 - uy * 7);
      ctx.lineTo(x1 + uy * 4, y1 + ux * 4);
      ctx.lineTo(x1 - uy * 4, y1 - ux * 4);
      ctx.closePath();
      ctx.fill();
      // etiket: okun ucunda, tuvalin içinde kalacak şekilde
      ctx.fillStyle = C.ink2;
      ctx.font = `11.5px ${C.ui}`;
      const tw = ctx.measureText(label).width;
      const lx = x1 + ux * 12, ly = y1 - uy * 12;
      const left = ux > 0.3 ? lx : ux < -0.3 ? lx - tw : lx - tw / 2;
      ctx.textAlign = "left";
      ctx.textBaseline = "middle";
      ctx.fillText(label, Math.max(6, Math.min(w - 6 - tw, left)), Math.max(10, Math.min(h - 10, ly + (uy > 0.3 ? -6 : uy < -0.3 ? 6 : 0))));
    };
    arrow(camera(lvlh(sunI)), 0.3, C.sun, eclipse ? "Güneş (gölgede)" : "Güneş", eclipse);
    arrow(body([0, 0, -1]), 0.18, C.series[0], "kamera (−Z)", false);
    ctx.fillStyle = C.muted;
    ctx.font = `11px ${C.ui}`;
    ctx.textAlign = "right";
    ctx.textBaseline = "bottom";
    ctx.fillText("hız yönü →", w - 8, h - 6);
  }

  function drawOrbit() {
    const canvas = $("orbit");
    const { ctx, w, h } = fit(canvas);
    ctx.clearRect(0, 0, w, h);
    const cx = w / 2, cy = h / 2, R = Math.min(w, h) * 0.36;
    ctx.fillStyle = C.earth;
    ctx.beginPath();
    ctx.arc(cx, cy, R * 0.6, 0, 2 * Math.PI);
    ctx.fill();
    ctx.strokeStyle = C.axis;
    ctx.lineWidth = 1.25;
    ctx.beginPath();
    ctx.arc(cx, cy, R, 0, 2 * Math.PI);
    ctx.stroke();
    // tutulma yayı: uydunun tutulmada olduğu açılar (son geçişten öğrenilir)
    ctx.strokeStyle = C.ink2;
    ctx.lineWidth = 5;
    ctx.lineCap = "butt";
    for (let d = 0; d < 360; d++) {
      if (eclipseBins[d] !== 2) continue;
      ctx.beginPath();
      ctx.arc(cx, cy, R, -((d + 0.6) * Math.PI) / 180, -((d - 0.6) * Math.PI) / 180);
      ctx.stroke();
    }
    const i = len - 1, b = orbitBasis(i);
    const u = Math.atan2(dot(b.r, b.m), dot(b.r, b.n));
    const sun = vec(i, O.sun_eci);
    const us = Math.atan2(dot(sun, b.m), dot(sun, b.n));
    // güneş yönü (yörünge düzlemine izdüşüm)
    const sx = cx + Math.cos(us) * (R + 16), sy = cy - Math.sin(us) * (R + 16);
    ctx.fillStyle = C.sun;
    ctx.beginPath();
    ctx.arc(sx, sy, 4.5, 0, 2 * Math.PI);
    ctx.fill();
    ctx.strokeStyle = C.sun;
    ctx.lineWidth = 1.5;
    for (let k = 0; k < 8; k++) {
      const a = (k * Math.PI) / 4;
      ctx.beginPath();
      ctx.moveTo(sx + Math.cos(a) * 7, sy + Math.sin(a) * 7);
      ctx.lineTo(sx + Math.cos(a) * 10, sy + Math.sin(a) * 10);
      ctx.stroke();
    }
    // uydu
    const px = cx + Math.cos(u) * R, py = cy - Math.sin(u) * R;
    ctx.beginPath();
    ctx.arc(px, py, 5, 0, 2 * Math.PI);
    ctx.fillStyle = C.accent;
    ctx.fill();
    ctx.lineWidth = 2;
    ctx.strokeStyle = C.surface;
    ctx.stroke();
    ctx.fillStyle = C.ink2;
    ctx.font = `11px ${C.ui}`;
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    ctx.fillText("Dünya", cx, cy);
  }

  // ------------------------------------------------------------------ durum şeridi
  const MODES = [["nominal", "Güneş yönelimi", "NOMINAL_SUN"], ["imaging", "Görüntüleme", "IMAGING · nadir yönelimi"], ["safe", "Güvenli mod", "SAFE · faydalı yük kapalı"]];
  const SHAPES = ['<circle cx="5" cy="5" r="4.5"/>', '<rect x="1" y="1" width="8" height="8" rx="1.5"/>', '<path d="M5 0.5 9.8 9.5H0.2z"/>'];
  let shownMode = -1;
  function updateStatus() {
    const t = last(0);
    $("st-time").textContent = clock(t);
    $("st-orbit").textContent = `yörünge ${Math.floor(t / ORBIT_PERIOD) + 1} · ${fmt((100 * (t % ORBIT_PERIOD)) / ORBIT_PERIOD, 0)}%`;
    const mode = Math.round(last(ch("fsw.mode")));
    if (mode !== shownMode) {
      const pill = $("st-mode");
      pill.dataset.state = MODES[mode][0];
      pill.querySelector("svg").innerHTML = SHAPES[mode];
      pill.querySelector("span").textContent = MODES[mode][1];
      shownMode = mode;
    }
    const reason = Math.round(last(O.safe_reason));
    $("st-mode-note").textContent = mode === 2 ? `SAFE · neden: ${reason & 1 ? "düşük şarj tahmini" : "limit ihlali"}` : MODES[mode][2];
    const ecl = last(O.eclipse) > 0.5;
    $("st-light").textContent = ecl ? "Tutulmada" : "Güneşte";
    $("st-beta").textContent = `β ${fmt(last(O.beta) * DEG, 1)}°`;
    const soc = last(O.soc_true), est = last(ch("eps.batt_soc_est"));
    $("st-soc").firstChild.textContent = fmt(soc * 100, 1);
    const meter = $("st-soc-meter");
    meter.firstElementChild.style.width = `${Math.max(0, Math.min(100, soc * 100))}%`;
    meter.dataset.level = soc < 0.2 ? "critical" : soc < 0.3 ? "low" : "ok";
    const shed = Math.round(last(O.load_shed));
    $("st-soc-note").textContent = shed ? (shed === 2 ? "bus kapalı (ölü bus)" : "yük atma etkin") : `tahmin ${fmt(est * 100, 1)}%`;
    $("st-bus").firstChild.textContent = fmt(last(ch("eps.bus_voltage")), 2);
    const ib = last(ch("eps.batt_current"));
    $("st-current").textContent = `batarya ${ib >= 0 ? "şarj" : "deşarj"} ${fmt(Math.abs(ib), 2)} A`;
    $("st-tbatt").firstChild.textContent = fmt(last(O.temp_true + 6), 1);
    $("st-heater").textContent = last(ch("th.heater_on")) > 0.5 ? "ısıtıcı açık" : "ısıtıcı kapalı";
    $("st-att").firstChild.textContent = fmt(last(O.true_att_err) * DEG, 2);
    $("st-att-note").textContent = `hedef: ${last(O.pointing) > 0.5 ? "nadir" : "güneş"}`;
    const pl = Math.round(last(ch("pl.state")));
    $("st-pl").textContent = ["Kapalı", "Bekleme", "Çekim"][pl];
    const tx = last(ch("com.tx_on")) > 0.5;
    $("st-buffer").textContent = `tampon ${fmt(last(ch("pl.buffer_fill")) * 100, 1)}%${tx ? " · veri iniyor" : ""}`;
  }

  // ------------------------------------------------------------------ telemetri tablosu
  let teleCells = null, lastTable = 0;
  function buildTable() {
    const grid = $("tele-grid");
    grid.replaceChildren();
    teleCells = [];
    const half = Math.ceil(api.channels.length / 2);
    for (const part of [api.channels.slice(0, half), api.channels.slice(half)]) {
      const table = document.createElement("table");
      const head = table.createTHead().insertRow();
      for (const [text, cls] of [["Kanal", ""], ["Değer", "num"], ["Birim", ""], ["Nominal aralık", "num"]]) {
        const th = document.createElement("th");
        th.textContent = text;
        if (cls) th.className = cls;
        head.append(th);
      }
      const body = table.createTBody();
      for (const c of part) {
        const row = body.insertRow();
        const name = row.insertCell();
        name.textContent = c.name;
        name.className = "mono";
        const val = row.insertCell();
        val.className = "num";
        row.insertCell().textContent = c.unit === "1" ? "—" : c.unit;
        const range = row.insertCell();
        range.className = "num";
        range.textContent = `${c.lo.toLocaleString(TR)} … ${c.hi.toLocaleString(TR)}`;
        teleCells.push({ cell: val, c });
      }
      grid.append(table);
    }
  }
  function updateTable(now) {
    if (!$("tele-details").open || now - lastTable < 250) return;
    lastTable = now;
    teleCells.forEach(({ cell, c }, k) => {
      const v = last(O.channels + k);
      cell.textContent = Math.abs(v) >= 1000 || (Math.abs(v) < 0.001 && v !== 0) ? v.toExponential(3).replace(".", ",") : v.toLocaleString(TR, { maximumFractionDigits: 4 });
      const slack = 5 * c.sigma + 1e-9;
      cell.classList.toggle("out", v < c.lo - slack || v > c.hi + slack);
    });
  }

  // ------------------------------------------------------------------ arızalar (tanıtım enjektörü)
  const SF = { bias: 0, drift: 1, stuck: 2, noise: 3 };
  const CF = { panel: 0, capacity: 1, rint: 2, friction: 3, heater: 4, latchup: 5, alpha: 6 };
  const sensor = (channel, kind) => (sev, t) => [api.addSensorFault(api.index[channel], kind, sev, t, -1)];
  const FAULTS = [
    { id: "gyro", label: "S1 bias · jiroskop x ekseni", unit: "σ", sev: 8, apply: sensor("adcs.gyro_x", SF.bias),
      desc: "Jiroskop okumasına sabit bir sapma eklenir. Yönelim birkaç derece kayar; kestirici sapmayı 1–2 dakikada öğrenir ve hata geri iner. Kapalı çevrim, kalıcı arızayı geçici bir ize çevirir." },
    { id: "sun", label: "S1 bias · güneş sensörü x bileşeni", unit: "σ", sev: 20, apply: sensor("adcs.sun_x", SF.bias),
      desc: "Güneş sensörü yanlış yön bildirir. Uçuş yazılımı uyduyu yanlış yöne çevirir: gerçek yönelim hatası kalıcı olarak büyür, kestirilen hata küçük kalır." },
    { id: "tbatt", label: "S1 bias · batarya termistörü yüksek okuyor", unit: "σ", sev: 550, apply: sensor("th.t_batt", SF.bias),
      desc: "Ölçülen batarya sıcaklığı +55 °C kayar (σ = 0,1 °C). Batarya aslında sağlıklı, ama uçuş yazılımı yalnız ölçümü görür: 60 s sonra SAFE'e girer, faydalı yük ve verici kapanır." },
    { id: "ibatt", label: "S2 drift · batarya akım sensörü", unit: "σ / 10 dk", sev: -40, apply: sensor("eps.batt_current", SF.drift),
      desc: "Akım ölçümü zamanla kayar. Coulomb sayacı bu akımı entegre ettiği için şarj tahmini gerçek şarjdan uzaklaşır (Güç sekmesi, Şarj durumu)." },
    { id: "vbus", label: "S3 stuck · bus gerilimi sensörü donuyor", unit: "", sev: null, apply: sensor("eps.bus_voltage", SF.stuck),
      desc: "Bus gerilimi okuması arıza anındaki değerde takılır. Tek kanalda görünür; başka hiçbir alt sisteme yayılmaz." },
    { id: "mag", label: "S4 noise · manyetometre x ekseni", unit: "σ", sev: 6, apply: sensor("adcs.mag_x", SF.noise),
      desc: "Manyetometreye ek gürültü biner. Yönelim kestirimi gürültülenir; tutulmada (güneş sensörü yokken) etkisi büyür." },
    { id: "panel", label: "C1 · açılır güneş dizisi bozuluyor", unit: "verim çarpanı", sev: 0.5,
      apply: (sev, t) => [api.addComponentFault(CF.panel, 3, sev, t, -1)],
      desc: "Açılır dizinin verimi düşer. Akımı ve batarya şarjı azalır; daha az elektrik çekildiği için panel yüzü biraz daha sıcak kalır." },
    { id: "batt", label: "C2 · batarya yaşlanması", unit: "kapasite çarpanı", sev: 0.7,
      apply: (sev, t) => [api.addComponentFault(CF.capacity, 0, sev, t, -1), api.addComponentFault(CF.rint, 0, 1.4, t, -1)],
      desc: "Kapasite düşer, iç direnç 1,4 katına çıkar. Tutulmada şarj daha derin salınır; coulomb sayacı eski kapasiteyi varsaydığı için tahmin gerçeğinden ayrılır." },
    { id: "rw", label: "C3 · reaksiyon tekeri 1 sürtünmesi", unit: "sürtünme çarpanı", sev: 10,
      apply: (sev, t) => [api.addComponentFault(CF.friction, 0, sev, t, -1)],
      desc: "Tekerin sürtünmesi artar. Aynı hızı korumak için daha fazla tork ve akım gerekir; ADCS gücü ve teker grubunun sıcaklığı yükselir." },
    { id: "heater", label: "C4 · batarya ısıtıcısı açık kalıyor", unit: "", sev: null,
      apply: (sev, t) => [api.addComponentFault(CF.heater, 0, 1, t, -1)],
      desc: "Isıtıcı anahtarı kapalı konumda kaynar. Batarya sürekli ısınır ve 3 W fazladan güç harcanır." },
    { id: "latchup", label: "C5 · faydalı yükte latch-up", unit: "A", sev: 1,
      apply: (sev, t) => [api.addComponentFault(CF.latchup, 0, sev, t, -1)],
      desc: "Faydalı yük fazladan akım çeker. Yük akımı sıçrar, faydalı yük ve dedektör ısınır, batarya daha az şarj olur." },
    { id: "coating", label: "C6 · +Z yüzünün kaplaması bozuluyor", unit: "soğurganlık çarpanı", sev: 1.3,
      apply: (sev, t) => [api.addComponentFault(CF.alpha, 4, sev, t, -1)],
      desc: "Güneşe bakan yüz daha çok ısı soğurur. Yüz ve ona bağlı iç düğümler yavaşça ısınır." },
  ];
  function describeSeverity(f, sev) {
    if (f.sev === null) return "";
    return ` (${sev.toLocaleString(TR)} ${f.unit})`;
  }
  function selectedFault() { return FAULTS.find((f) => f.id === $("sel-fault").value) || FAULTS[0]; }
  function syncFaultForm() {
    const f = selectedFault();
    $("fault-desc").textContent = f.desc;
    const inp = $("inp-severity");
    inp.disabled = f.sev === null;
    inp.value = f.sev === null ? "" : f.sev;
    $("lbl-severity").textContent = f.sev === null ? "Şiddet" : `Şiddet (${f.unit})`;
  }
  function renderFaultList() {
    const list = $("fault-list");
    list.replaceChildren();
    if (!activeFaults.length) {
      const li = document.createElement("li");
      li.className = "empty";
      li.textContent = "Etkin arıza yok. Uydu nominal çalışıyor.";
      list.append(li);
      return;
    }
    for (const entry of activeFaults) {
      const li = document.createElement("li");
      const text = document.createElement("span");
      const badge = document.createElement("span");
      badge.className = "badge";
      badge.innerHTML = '<svg viewBox="0 0 10 10" aria-hidden="true"><path d="M5 0.5 9.8 9.5H0.2z"/></svg>';
      const label = document.createElement("span");
      label.textContent = ` ${entry.text} · ${clock(entry.t0)} anından beri`;
      text.append(badge, label);
      const btn = document.createElement("button");
      btn.type = "button";
      btn.textContent = "Kaldır";
      btn.addEventListener("click", () => {
        entry.ids.forEach((id) => api.removeFault(id));
        activeFaults.splice(activeFaults.indexOf(entry), 1);
        renderFaultList();
      });
      li.append(text, btn);
      list.append(li);
    }
  }
  function injectFault(f = selectedFault(), sevInput = $("inp-severity").value) {
    const raw = Number(sevInput);
    const sev = f.sev === null ? 0 : Number.isFinite(raw) && sevInput !== "" ? raw : f.sev;
    const t = last(0);
    const ids = f.apply(sev, t).filter((id) => id > 0);
    if (!ids.length) return;
    activeFaults.push({ ids, text: f.label + describeSeverity(f, sev), t0: t });
    renderFaultList();
  }
  // Senaryo bağlantısı: adres "#tbatt" gibi bir arıza adıyla biterse sayfa o arıza enjekte edilmiş hâlde açılır
  // (arıza T+25:00'te başlar, 15 dakika sonrası gösterilir).
  const SCENARIO_TABS = { gyro: "adcs", sun: "adcs", mag: "adcs", rw: "adcs", tbatt: "thermal", heater: "thermal", coating: "thermal",
                          ibatt: "eps", vbus: "eps", panel: "eps", batt: "eps", latchup: "payload" };
  function openScenario() {
    const f = FAULTS.find((x) => x.id === location.hash.slice(1));
    if (!f) return false;
    $("sel-fault").value = f.id;
    syncFaultForm();
    injectFault(f, "");
    advance(900);
    selectTab(SCENARIO_TABS[f.id] || "adcs");
    return true;
  }
  function selectTab(name) {
    activeTab = name;
    document.querySelectorAll(".tab").forEach((t) => t.setAttribute("aria-selected", String(t.dataset.tab === name)));
    buildCharts();
  }

  // ------------------------------------------------------------------ döngü
  let timeline;
  function render(now) {
    if (dirty) {
      readColors();
      const view = viewRange();
      for (const c of charts) c.draw(view);
      timeline.draw(view);
      drawSat();
      drawOrbit();
      updateStatus();
      dirty = false;
    }
    updateTable(now);
  }
  function frame(now) {
    const dt = Math.min(0.1, (now - lastFrame) / 1000);
    lastFrame = now;
    if (running) {
      acc += dt * speed;
      let n = Math.floor(acc);
      acc -= n;
      const deadline = performance.now() + 12; // kare başına en çok ~12 ms benzetim
      while (n > 0 && performance.now() < deadline) {
        const k = Math.min(n, 100);
        advance(k);
        n -= k;
      }
      if (n > 0) acc = 0; // yetişemiyorsa birikeni bırak
    }
    render(now);
    requestAnimationFrame(frame);
  }

  async function main() {
    let engine;
    try {
      engine = await loadEngine();
    } catch (err) {
      const box = document.createElement("div");
      box.className = "load-error";
      box.textContent = "Simülatör çekirdeği yüklenemedi. Sayfayı bir web sunucusundan açın (ör. make web-serve) ve web/dist klasörünün derlendiğinden emin olun (make web).";
      document.querySelector(".wrap").prepend(box);
      console.error(err);
      return;
    }
    mod = engine.mod;
    api = bind(mod);
    RS = api.rowSize;
    O = Object.fromEntries(["channels", "soc_true", "true_att_err", "est_att_err", "eclipse", "beta", "r_eci", "v_eci", "sun_eci", "q_b_i",
      "panel_power", "load_power", "temp_true", "load_shed", "pointing", "payload_enable", "safe_entries", "safe_reason", "buffer_mbit",
      "data_generated", "data_downlinked", "fault_active"].map((n) => [n, api.offset(n)]));
    hist = new Float64Array(CAP * RS);
    $("engine").textContent = engine.name;

    for (const f of FAULTS) {
      const opt = document.createElement("option");
      opt.value = f.id;
      opt.textContent = f.label;
      $("sel-fault").append(opt);
    }
    syncFaultForm();
    buildTable();
    timeline = new Timeline($("chart-timeline"));
    readColors();
    restart();
    if (!openScenario()) buildCharts();
    window.addEventListener("hashchange", () => { restart(); if (!openScenario()) buildCharts(); });

    $("btn-run").addEventListener("click", () => {
      running = !running;
      $("btn-run").textContent = running ? "Duraklat" : "Devam et";
    });
    $("sel-speed").addEventListener("change", (e) => { speed = Number(e.target.value); acc = 0; });
    $("sel-window").addEventListener("change", (e) => { windowSec = Number(e.target.value); dirty = true; });
    $("btn-reset").addEventListener("click", restart);
    $("sel-ltan").addEventListener("change", restart);
    $("inp-seed").addEventListener("change", restart);
    $("sel-fault").addEventListener("change", syncFaultForm);
    $("fault-form").addEventListener("submit", (e) => { e.preventDefault(); injectFault(); });
    $("btn-clear").addEventListener("click", () => { api.clearFaults(); activeFaults.length = 0; renderFaultList(); });
    for (const tab of document.querySelectorAll(".tab")) tab.addEventListener("click", () => selectTab(tab.dataset.tab));
    window.addEventListener("resize", () => { dirty = true; });
    window.matchMedia("(prefers-color-scheme: dark)").addEventListener("change", () => { dirty = true; });
    new MutationObserver(() => { dirty = true; }).observe(document.documentElement, { attributes: true, attributeFilter: ["data-theme"] });

    window.satood = { api, advance, restart, state: () => ({ t: last(0), len, mode: Math.round(last(ch("fsw.mode"))) }), engine: engine.name };
    lastFrame = performance.now();
    requestAnimationFrame(frame);
  }
  main();
})();
