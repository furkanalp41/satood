/* SatOOD canlı simülatör — üç boyutlu sahne (three.js).

   Sahne yalnız çizer; hiçbir şeyi kendisi hesaplamaz. Konum, hız, güneş yönü, yönelim kuaterniyonu, tutulma,
   sıcaklıklar ve teker hızları simülatör çekirdeğinden (web/src/satood_wasm.cc) gelir.

   İki sahne, tek kamera yönelimi:
     A (uzay)  : Dünya, atmosfer, yıldızlar, Güneş. Birim megametre (1 = 1000 km), eksenler ECI.
     B (uydu)  : uydu modeli, birim metre, uydu orijinde, eksenler yine ECI.
   Dünya'nın yarıçapı 6371 km, uydu 0,37 m: tek sahnede kayan nokta duyarlığı yetmez. Önce A çizilir, derinlik
   tamponu temizlenir, aynı bakış yönüyle B çizilir.

   Uydu geometrisi modellerdeki sayılardan gelir: gövde 0,100 × 0,226 × 0,366 m (ısıl modelin yüz alanları),
   hücreler +X, ±Y yüzlerinde ve +Z ucundaki iki açılır kanatta (EPS panel alanları ve normalleri), kamera −Z'de
   (ADCS boresight), güneşe çevrilen eksen +Z. */
"use strict";
window.SatScene = (() => {
  const R_E = 6.371; // Mm
  const OMEGA_E = 7.2921159e-5; // rad/s
  const HX = 0.05, HY = 0.113, HZ = 0.183; // gövde yarı boyutları (m)
  const T_LO = -30, T_HI = 50; // ısıl görünümün sabit ölçeği (°C)
  // Sıralı (tek yönlü, açıklığı tekdüze artan) ısıl renk rampası; koyu sahnede en soğuk uç da seçilebilsin diye
  // siyahtan değil koyu mordan başlar.
  const RAMP = ["#2a0f5c", "#5a1379", "#8a2271", "#b6345f", "#dc4f43", "#f37a22", "#fbab14", "#f6dc4c", "#fcffa4"];

  const NOISE = `
    float hash(vec3 p){ p = fract(p * 0.3183099 + 0.1); p *= 17.0; return fract(p.x * p.y * p.z * (p.x + p.y + p.z)); }
    float vnoise(vec3 x){
      vec3 i = floor(x), f = fract(x); f = f * f * (3.0 - 2.0 * f);
      return mix(mix(mix(hash(i), hash(i + vec3(1,0,0)), f.x), mix(hash(i + vec3(0,1,0)), hash(i + vec3(1,1,0)), f.x), f.y),
                 mix(mix(hash(i + vec3(0,0,1)), hash(i + vec3(1,0,1)), f.x), mix(hash(i + vec3(0,1,1)), hash(i + vec3(1,1,1)), f.x), f.y), f.z);
    }
    float fbm(vec3 p){ float a = 0.5, s = 0.0; for (int k = 0; k < 4; k++) { s += a * vnoise(p); p *= 2.03; a *= 0.5; } return s; }`;

  const EARTH_VERT = `
    varying vec2 vUv; varying vec3 vN; varying vec3 vP; varying vec3 vObj;
    void main(){
      vUv = uv; vObj = normalize(position);
      vN = normalize(mat3(modelMatrix) * normal);
      vec4 wp = modelMatrix * vec4(position, 1.0); vP = wp.xyz;
      gl_Position = projectionMatrix * viewMatrix * wp;
    }`;
  // Gündüz: Blue Marble + bulut; gece: şehir ışıkları; okyanusta güneş parlaması; ufka doğru atmosfer pusu.
  // Doku çözünürlüğü yakından yetmediği için (10 km/piksel) bulut kenarlarına ve yüzeye gürültü ayrıntısı eklenir.
  const EARTH_FRAG = `
    uniform sampler2D dayMap, nightMap, maskMap; uniform vec3 sunDir; uniform float cloudShift, sunGain;
    varying vec2 vUv; varying vec3 vN; varying vec3 vP; varying vec3 vObj;
    ${NOISE}
    void main(){
      vec3 N = normalize(vN), V = normalize(cameraPosition - vP);
      float ndl = dot(N, sunDir), d = max(ndl, 0.0);
      float water = texture2D(maskMap, vUv).g;
      float c0 = texture2D(maskMap, vUv + vec2(cloudShift, 0.0)).r;
      float cloud = smoothstep(0.16, 0.8, c0 * (0.66 + 0.6 * fbm(vObj * 260.0 + 7.0) + 0.5 * (fbm(vObj * 1500.0 + 3.0) - 0.45)));
      vec3 alb = texture2D(dayMap, vUv).rgb * (1.0 + 0.3 * fbm(vObj * 700.0) + 0.25 * (fbm(vObj * 3200.0) - 0.45));
      // hava ışığı: atmosferin saçtığı mavi, okyanusu tam tepeden bakarken de siyah bırakmaz
      vec3 col = (alb + vec3(0.035, 0.075, 0.16)) * d * sunGain;
      vec3 H = normalize(V + sunDir); float nh = max(dot(N, H), 0.0);
      float glint = 0.55 * pow(nh, 60.0) + 2.5 * pow(nh, 500.0);
      col += water * (1.0 - cloud) * glint * vec3(1.0, 0.95, 0.85) * sunGain * smoothstep(0.0, 0.12, ndl);
      col = mix(col, vec3(0.96) * d * sunGain, cloud * 0.93);
      float night = 1.0 - smoothstep(-0.16, 0.04, ndl);
      col += max(texture2D(nightMap, vUv).rgb - 0.07, 0.0) * vec3(1.0, 0.8, 0.52) * night * (1.0 - 0.8 * cloud) * 1.9;
      col += (vec3(0.006, 0.008, 0.013) + cloud * vec3(0.012, 0.014, 0.02)) * night; // gece yüzü: zayıf ay/yıldız ışığı
      float fres = pow(1.0 - max(dot(N, V), 0.0), 2.6);
      vec3 haze = mix(vec3(0.62, 0.3, 0.16), vec3(0.3, 0.55, 1.0), smoothstep(0.0, 0.32, ndl)) * smoothstep(-0.12, 0.2, ndl);
      col = col * (1.0 - 0.5 * fres) + haze * fres * (0.45 + 0.85 * d);
      float term = smoothstep(-0.08, 0.06, ndl) * (1.0 - smoothstep(0.06, 0.34, ndl));
      col *= mix(vec3(1.0), vec3(1.0, 0.8, 0.62), 0.45 * term);
      gl_FragColor = vec4(col, 1.0);
      #include <tonemapping_fragment>
      #include <colorspace_fragment>
    }`;
  // Atmosfer kabuğu: bakış ışınının Dünya merkezine en yakın geçtiği yükseklikle üstel sönen ince mavi çizgi;
  // gün doğumu/batımında turuncuya döner, güneşe doğru bakarken ileri saçılmayla parlar.
  const ATMO_FRAG = `
    uniform vec3 sunDir; uniform float radius; varying vec3 vP;
    void main(){
      vec3 rd = normalize(vP - cameraPosition);
      vec3 pc = cameraPosition + rd * max(-dot(cameraPosition, rd), 0.0);
      float dmin = length(pc);
      float dens = exp(-max(dmin - radius, 0.0) / (0.0052 * radius));
      float ndl = dot(pc / dmin, sunDir);
      vec3 c = mix(vec3(1.0, 0.42, 0.14), vec3(0.28, 0.54, 1.0), smoothstep(-0.1, 0.25, ndl));
      float fwd = pow(max(dot(rd, sunDir), 0.0), 6.0);
      vec3 glow = c * smoothstep(-0.3, 0.1, ndl) * (1.15 + 2.6 * fwd) + vec3(0.02, 0.05, 0.03); // gece: zayıf hava ışıması
      gl_FragColor = vec4(glow * dens, 1.0);
      #include <tonemapping_fragment>
      #include <colorspace_fragment>
    }`;
  // Uydunun gördüğü çevre (yansımalar ve Dünya ışığı için): uzay siyah, Dünya diski güneş alan yüzüyle aydınlık.
  const ENV_FRAG = `
    uniform vec3 earthDir, sunDir; uniform float rr; varying vec3 vDir;
    void main(){
      vec3 d = normalize(vDir), o = -earthDir * rr;
      float b = dot(o, d), disc = b * b - (dot(o, o) - 1.0);
      vec3 col = vec3(0.004);
      if (disc > 0.0 && b < 0.0) {
        vec3 n = normalize(o + d * (-b - sqrt(disc)));
        col = vec3(0.3, 0.4, 0.58) * max(dot(n, sunDir), 0.0) * 2.4 + vec3(0.006, 0.008, 0.013);
      }
      gl_FragColor = vec4(col, 1.0);
    }`;

  function create(canvas, opts) {
    const T = window.THREE;
    if (!T) return null;
    // Önce yalın bir deneme: WebGL2 yoksa three.js'i hiç çağırma (konsola hata basmasın), sayfa sahnesiz çalışsın.
    {
      const probe = document.createElement("canvas").getContext("webgl2");
      if (!probe) return null;
      const lose = probe.getExtension("WEBGL_lose_context");
      if (lose) lose.loseContext();
    }
    let renderer;
    try {
      renderer = new T.WebGLRenderer({ canvas, antialias: true, powerPreference: "high-performance" });
    } catch (err) {
      console.warn("WebGL başlatılamadı:", err);
      return null;
    }
    const assets = opts.assets || "assets/";
    const labelLayer = opts.labelLayer;
    const reducedMotion = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    renderer.autoClear = false;
    renderer.toneMapping = T.ACESFilmicToneMapping;
    renderer.toneMappingExposure = 1.12;
    renderer.shadowMap.enabled = true;
    renderer.shadowMap.type = T.PCFSoftShadowMap;
    const maxAniso = renderer.capabilities.getMaxAnisotropy();
    const loader = new T.TextureLoader();
    const load = (name, srgb, done) => {
      const t = loader.load(assets + name, (tex) => { if (done) done(tex); api.dirty = true; });
      if (srgb) t.colorSpace = T.SRGBColorSpace;
      t.anisotropy = maxAniso;
      return t;
    };
    const V3 = (x = 0, y = 0, z = 0) => new T.Vector3(x, y, z);

    // ================================================================ sahne A: uzay
    const sceneA = new T.Scene();
    const camA = new T.PerspectiveCamera(38, 1, 0.02, 4000);
    const sunDir = V3(1, 0, 0);

    const dayMap = load("earth_day.jpg", true), nightMap = load("earth_night.jpg", true), maskMap = load("earth_masks.jpg", false);
    for (const t of [dayMap, nightMap, maskMap]) t.wrapS = T.RepeatWrapping;
    const earthMat = new T.ShaderMaterial({
      uniforms: { dayMap: { value: dayMap }, nightMap: { value: nightMap }, maskMap: { value: maskMap }, sunDir: { value: sunDir },
                  cloudShift: { value: 0 }, sunGain: { value: 2.3 } },
      vertexShader: EARTH_VERT, fragmentShader: EARTH_FRAG,
    });
    const earthSpin = new T.Group(); // ECI -> ECEF: Z ekseni etrafında dönme
    const earth = new T.Mesh(new T.SphereGeometry(R_E, 192, 96), earthMat);
    earth.rotation.x = Math.PI / 2; // kürenin kutbu Y'den Z'ye (ECI: Z = kuzey)
    earthSpin.add(earth);
    sceneA.add(earthSpin);

    const atmo = new T.Mesh(new T.SphereGeometry(R_E * 1.045, 128, 64), new T.ShaderMaterial({
      uniforms: { sunDir: { value: sunDir }, radius: { value: R_E } },
      vertexShader: "varying vec3 vP; void main(){ vec4 wp = modelMatrix * vec4(position, 1.0); vP = wp.xyz; gl_Position = projectionMatrix * viewMatrix * wp; }",
      fragmentShader: ATMO_FRAG, side: T.BackSide, transparent: true, blending: T.AdditiveBlending, depthWrite: false,
    }));
    sceneA.add(atmo);

    // yıldızlar: tohumlu sözde rastgele (her açılışta aynı gök), bir büyük çember boyunca yoğunlaşan Samanyolu bandı
    {
      let seed = 20261112;
      const rnd = () => { seed = (seed * 1664525 + 1013904223) >>> 0; return seed / 4294967296; };
      const pole = V3(0.47, -0.2, 0.86).normalize(); // gökada kutbu (yaklaşık)
      const make = (count, size, lo, hi) => {
        const pos = new Float32Array(count * 3), col = new Float32Array(count * 3);
        const p = V3();
        for (let k = 0; k < count; k++) {
          for (;;) {
            p.set(rnd() * 2 - 1, rnd() * 2 - 1, rnd() * 2 - 1);
            const l = p.length();
            if (l > 1 || l < 0.05) continue;
            p.divideScalar(l);
            if (rnd() < 0.3 + 0.7 * Math.exp(-Math.pow(p.dot(pole) / 0.22, 2))) break;
          }
          p.multiplyScalar(1800).toArray(pos, k * 3);
          const b = lo + (hi - lo) * Math.pow(rnd(), 3.2), warm = rnd();
          col[k * 3] = b * (0.82 + 0.18 * warm); col[k * 3 + 1] = b * 0.9; col[k * 3 + 2] = b * (1.0 - 0.22 * warm);
        }
        const g = new T.BufferGeometry();
        g.setAttribute("position", new T.BufferAttribute(pos, 3));
        g.setAttribute("color", new T.BufferAttribute(col, 3));
        sceneA.add(new T.Points(g, new T.PointsMaterial({ size, sizeAttenuation: false, vertexColors: true, transparent: true,
          depthWrite: false, blending: T.AdditiveBlending })));
      };
      make(7000, 1.25, 0.12, 0.9);
      make(500, 2.2, 0.5, 1.0);
    }

    // Güneş: çekirdek + hale + ince ışın çizgileri (toplamsal); Dünya'nın arkasında derinlik testiyle kaybolur
    const sunSprite = (() => {
      const c = document.createElement("canvas");
      c.width = c.height = 512;
      const g = c.getContext("2d");
      const grad = g.createRadialGradient(256, 256, 0, 256, 256, 256);
      grad.addColorStop(0, "rgba(255,255,255,1)");
      grad.addColorStop(0.035, "rgba(255,252,240,1)");
      grad.addColorStop(0.07, "rgba(255,236,190,0.55)");
      grad.addColorStop(0.2, "rgba(255,214,150,0.16)");
      grad.addColorStop(0.5, "rgba(255,200,140,0.04)");
      grad.addColorStop(1, "rgba(255,200,140,0)");
      g.fillStyle = grad;
      g.fillRect(0, 0, 512, 512);
      g.globalCompositeOperation = "lighter";
      for (let k = 0; k < 6; k++) {
        g.save();
        g.translate(256, 256);
        g.rotate((k * Math.PI) / 6 + 0.2);
        const s = g.createLinearGradient(-250, 0, 250, 0);
        s.addColorStop(0, "rgba(255,240,210,0)");
        s.addColorStop(0.5, "rgba(255,240,210,0.34)");
        s.addColorStop(1, "rgba(255,240,210,0)");
        g.fillStyle = s;
        g.fillRect(-250, -1, 500, 2);
        g.restore();
      }
      const tex = new T.CanvasTexture(c);
      tex.colorSpace = T.SRGBColorSpace;
      const sp = new T.Sprite(new T.SpriteMaterial({ map: tex, blending: T.AdditiveBlending, depthWrite: false, toneMapped: false }));
      sp.scale.setScalar(420);
      sceneA.add(sp);
      return sp;
    })();

    // yörünge görünümü: yörünge çizgisi ve uydu işareti; görüntüleme sırasında yer izi halkası
    const orbitLine = (() => {
      const pts = [];
      for (let k = 0; k < 256; k++) pts.push(V3(Math.cos((k * Math.PI) / 128), Math.sin((k * Math.PI) / 128), 0));
      const line = new T.LineLoop(new T.BufferGeometry().setFromPoints(pts),
        new T.LineBasicMaterial({ color: 0x8fbcff, transparent: true, opacity: 0.75 }));
      line.matrixAutoUpdate = false;
      sceneA.add(line);
      return line;
    })();
    const marker = (() => {
      const c = document.createElement("canvas");
      c.width = c.height = 64;
      const g = c.getContext("2d");
      g.strokeStyle = "rgba(255,255,255,0.9)";
      g.lineWidth = 3;
      g.beginPath(); g.arc(32, 32, 20, 0, 2 * Math.PI); g.stroke();
      g.fillStyle = "#ffffff";
      g.beginPath(); g.arc(32, 32, 7, 0, 2 * Math.PI); g.fill();
      const sp = new T.Sprite(new T.SpriteMaterial({ map: new T.CanvasTexture(c), depthTest: false, sizeAttenuation: false, toneMapped: false }));
      sp.scale.setScalar(0.045);
      sceneA.add(sp);
      return sp;
    })();
    const footprint = new T.Mesh(new T.RingGeometry(0.03, 0.04, 64),
      new T.MeshBasicMaterial({ color: 0x9fd0ff, transparent: true, opacity: 0.9, side: T.DoubleSide, depthWrite: false, toneMapped: false }));
    sceneA.add(footprint);

    // ================================================================ sahne B: uydu
    const sceneB = new T.Scene();
    const camB = new T.PerspectiveCamera(38, 1, 0.03, 90);
    const sunLight = new T.DirectionalLight(0xfff4e6, 3.4);
    sunLight.castShadow = true;
    sunLight.shadow.mapSize.set(2048, 2048);
    Object.assign(sunLight.shadow.camera, { left: -0.7, right: 0.7, top: 0.7, bottom: -0.7, near: 0.5, far: 8 });
    sunLight.shadow.bias = -0.0004;
    sunLight.shadow.normalBias = 0.003;
    sceneB.add(sunLight, sunLight.target);
    const fill = new T.AmbientLight(0x8fa6c8, 0.05);
    sceneB.add(fill);

    const pmrem = new T.PMREMGenerator(renderer);
    const envUniforms = { earthDir: { value: V3(0, 0, -1) }, sunDir: { value: sunDir }, rr: { value: 1.078 } };
    const envScene = new T.Scene();
    envScene.add(new T.Mesh(new T.SphereGeometry(10, 32, 16), new T.ShaderMaterial({
      uniforms: envUniforms, side: T.BackSide, fragmentShader: ENV_FRAG,
      vertexShader: "varying vec3 vDir; void main(){ vDir = position; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }",
    })));
    let envTarget = null, envAt = -1e9;
    const envSun = V3(), envEarth = V3();
    let envLight = -1;

    // ---- malzemeler
    const mStruct = new T.MeshStandardMaterial({ color: 0x33373e, metalness: 0.85, roughness: 0.45 });
    const mPcb = new T.MeshStandardMaterial({ color: 0x0f1310, metalness: 0.25, roughness: 0.6 });
    const mRad = new T.MeshStandardMaterial({ color: 0xe9ebee, metalness: 0.0, roughness: 0.5 });
    const mBlack = new T.MeshStandardMaterial({ color: 0x08090b, metalness: 0.3, roughness: 0.75 });
    const mTape = new T.MeshStandardMaterial({ color: 0xcbb36a, metalness: 0.95, roughness: 0.3 });
    const mPatch = new T.MeshStandardMaterial({ color: 0xdcdcd6, metalness: 0.0, roughness: 0.45 });
    const mCopper = new T.MeshStandardMaterial({ color: 0xc98a4b, metalness: 1.0, roughness: 0.3 });
    const mGlass = new T.MeshPhysicalMaterial({ color: 0x070d24, metalness: 0.85, roughness: 0.04, clearcoat: 1, clearcoatRoughness: 0.03 });
    // çok katmanlı yalıtım (altın kapton folyo): doku her yüzün boyuna göre döşenir, aynı doku kabartma olarak da kullanılır
    const mliUsers = [];
    const mli = (w, h) => {
      const m = new T.MeshStandardMaterial({ color: 0xffcf78, metalness: 0.8, roughness: 0.34 });
      mliUsers.push({ m, w, h });
      return m;
    };
    load("mli_foil.jpg", true, (tex) => {
      for (const u of mliUsers) {
        const a = tex.clone(), b = tex.clone();
        for (const t of [a, b]) { t.wrapS = t.wrapT = T.MirroredRepeatWrapping; t.repeat.set(u.w / 0.11, u.h / 0.11); t.needsUpdate = true; }
        b.colorSpace = T.NoColorSpace;
        u.m.map = a; u.m.bumpMap = b; u.m.bumpScale = 1.4; u.m.color.set(0xffffff);
        u.m.needsUpdate = true;
      }
    });
    // güneş hücreleri: köşeleri kesik üç eklemli hücreler, ince parmak çizgileri, baralar, hücre arası bağlantılar
    const cellTexture = (cols, rows, aspect) => {
      const W = 512, Hh = Math.round(512 * aspect);
      const c = document.createElement("canvas");
      c.width = W; c.height = Hh;
      const g = c.getContext("2d");
      g.fillStyle = "#07080b";
      g.fillRect(0, 0, W, Hh);
      const mx = W * 0.05, my = Hh * 0.04, gap = 5;
      const cw = (W - 2 * mx - gap * (cols - 1)) / cols, chh = (Hh - 2 * my - gap * (rows - 1)) / rows;
      for (let i = 0; i < cols; i++) for (let j = 0; j < rows; j++) {
        const x = mx + i * (cw + gap), y = my + j * (chh + gap), k = Math.min(cw, chh) * 0.13;
        g.beginPath();
        g.moveTo(x + k, y); g.lineTo(x + cw - k, y); g.lineTo(x + cw, y + k); g.lineTo(x + cw, y + chh - k);
        g.lineTo(x + cw - k, y + chh); g.lineTo(x + k, y + chh); g.lineTo(x, y + chh - k); g.lineTo(x, y + k);
        g.closePath();
        const grad = g.createLinearGradient(x, y, x + cw, y + chh);
        grad.addColorStop(0, "#16256a"); grad.addColorStop(0.5, "#24399a"); grad.addColorStop(1, "#141f5c");
        g.fillStyle = grad;
        g.fill();
        g.save();
        g.clip();
        g.strokeStyle = "rgba(160,178,230,0.13)";
        g.lineWidth = 1;
        for (let yy = y + 3; yy < y + chh; yy += 4) { g.beginPath(); g.moveTo(x, yy); g.lineTo(x + cw, yy); g.stroke(); }
        g.fillStyle = "rgba(205,210,222,0.6)";
        g.fillRect(x + cw * 0.3 - 1, y, 2, chh);
        g.fillRect(x + cw * 0.7 - 1, y, 2, chh);
        g.restore();
        g.strokeStyle = "rgba(120,140,200,0.35)";
        g.stroke();
        if (j < rows - 1) { g.fillStyle = "rgba(190,195,205,0.7)"; g.fillRect(x + cw * 0.3 - 3, y + chh, 6, gap); g.fillRect(x + cw * 0.7 - 3, y + chh, 6, gap); }
      }
      const tex = new T.CanvasTexture(c);
      tex.colorSpace = T.SRGBColorSpace;
      tex.anisotropy = maxAniso;
      return tex;
    };
    const cellMat = (cols, rows, aspect) => new T.MeshPhysicalMaterial({ map: cellTexture(cols, rows, aspect), metalness: 0.0, roughness: 0.32,
      clearcoat: 1, clearcoatRoughness: 0.06 });

    // ---- geometri
    const sat = new T.Group();
    sceneB.add(sat);
    const skin = new T.Group(), inner = new T.Group();
    sat.add(skin, inner);
    inner.visible = false;
    const shadowed = (m) => { m.castShadow = true; m.receiveShadow = true; return m; };
    const box = (parent, sx, sy, sz, x, y, z, mat) => {
      const m = shadowed(new T.Mesh(new T.BoxGeometry(sx, sy, sz), mat));
      m.position.set(x, y, z);
      parent.add(m);
      return m;
    };
    const cyl = (parent, r, h, axis, x, y, z, mat, open = false) => {
      const m = shadowed(new T.Mesh(new T.CylinderGeometry(r, r, h, 40, 1, open), mat));
      if (axis === "z") m.rotation.x = Math.PI / 2;
      if (axis === "x") m.rotation.z = Math.PI / 2;
      m.position.set(x, y, z);
      parent.add(m);
      return m;
    };
    // gövde çekirdeği: yüz başına ayrı malzeme (BoxGeometry sırası: +X, −X, +Y, −Y, +Z, −Z = ısıl düğümler 0..5)
    const faceMats = [mPcb, mPcb, mPcb, mPcb, mPcb, mPcb].map((m) => m.clone());
    const thermalFace = faceMats.map(() => new T.MeshBasicMaterial({ transparent: true, opacity: 0.2, depthWrite: false, side: T.DoubleSide, toneMapped: false }));
    const core = shadowed(new T.Mesh(new T.BoxGeometry(2 * HX - 0.002, 2 * HY - 0.002, 2 * HZ - 0.002), faceMats));
    sat.add(core);
    // raylar ve uç çerçeveleri
    const frame = new T.Group();
    sat.add(frame);
    for (const sx of [-1, 1]) for (const sy of [-1, 1]) box(frame, 0.0085, 0.0085, 2 * HZ + 0.012, sx * (HX - 0.003), sy * (HY - 0.003), 0, mStruct);
    for (const sz of [-1, 1]) {
      for (const sx of [-1, 1]) box(frame, 0.0085, 2 * HY, 0.0085, sx * (HX - 0.003), 0, sz * (HZ - 0.003), mStruct);
      for (const sy of [-1, 1]) box(frame, 2 * HX, 0.0085, 0.0085, 0, sy * (HY - 0.003), sz * (HZ - 0.003), mStruct);
    }
    // +X: gövde paneli (0,048 m² hücre) + güneş sensörü
    box(skin, 0.0016, 0.196, 0.246, HX + 0.0008, 0, 0.045, cellMat(4, 6, 0.246 / 0.196));
    box(skin, 0.003, 0.022, 0.022, HX + 0.0015, 0.06, -0.135, mBlack);
    box(skin, 0.0034, 0.012, 0.012, HX + 0.0017, 0.06, -0.135, mGlass);
    // ±Y: gövde panelleri (0,024 m² hücre)
    for (const s of [-1, 1]) box(skin, 0.085, 0.0016, 0.284, 0, s * (HY + 0.0008), 0.03, cellMat(2, 7, 0.284 / 0.085));
    // −X: radyatör (beyaz), altında yalıtım, yıldız izleyici
    box(skin, 0.0012, 0.2, 0.2, -HX - 0.0006, 0, 0.07, mRad);
    box(skin, 0.0014, 0.2, 0.13, -HX - 0.0007, 0, -0.105, mli(0.2, 0.13));
    cyl(skin, 0.019, 0.05, "x", -HX - 0.025, -0.045, -0.105, mBlack, true);
    cyl(skin, 0.017, 0.004, "x", -HX - 0.004, -0.045, -0.105, mGlass);
    // +Z ucu (güneşe bakan): yalıtım, GPS anteni, güneş sensörü
    box(skin, 0.086, 0.2, 0.0014, 0, 0, HZ + 0.0007, mli(0.086, 0.2));
    box(skin, 0.026, 0.026, 0.004, 0, 0.05, HZ + 0.003, mPatch);
    box(skin, 0.014, 0.014, 0.0044, 0, 0.05, HZ + 0.0032, mCopper);
    box(skin, 0.02, 0.02, 0.003, 0, -0.05, HZ + 0.0025, mBlack);
    box(skin, 0.011, 0.011, 0.0034, 0, -0.05, HZ + 0.0027, mGlass);
    // −Z ucu: kamera (boresight −Z), S-bandı yama anteni, yalıtım
    box(skin, 0.086, 0.2, 0.0014, 0, 0, -HZ - 0.0007, mli(0.086, 0.2));
    cyl(skin, 0.036, 0.034, "z", 0, 0.04, -HZ - 0.017, mBlack, true);
    cyl(skin, 0.0375, 0.006, "z", 0, 0.04, -HZ - 0.003, mStruct, true);
    cyl(skin, 0.034, 0.003, "z", 0, 0.04, -HZ - 0.007, mGlass);
    box(skin, 0.036, 0.036, 0.004, 0, -0.06, -HZ - 0.003, mPatch);
    box(skin, 0.02, 0.02, 0.0044, 0, -0.06, -HZ - 0.0032, mCopper);
    // UHF şerit antenler (−Z ucunda, ±Y'ye açılır)
    box(skin, 0.006, 0.17, 0.0006, 0.034, HY + 0.085, -HZ + 0.006, mTape);
    box(skin, 0.006, 0.17, 0.0006, -0.034, -HY - 0.085, -HZ + 0.006, mTape);
    // açılır kanatlar: +Z ucunda menteşeli, hücreler +Z'ye bakar (toplam 0,036 m² hücre)
    const wingCells = cellMat(2, 5, 0.224 / 0.098);
    for (const s of [-1, 1]) {
      box(skin, 0.098, 0.224, 0.003, 0, s * (HY + 0.008 + 0.112), HZ - 0.0015, [mBlack, mBlack, mBlack, mBlack, wingCells, mBlack]);
      for (const sx of [-1, 1]) cyl(skin, 0.004, 0.02, "x", sx * 0.03, s * (HY + 0.004), HZ - 0.0015, mStruct);
    }
    // iç düğümler (ısıl görünümde): batarya, OBC, faydalı yük optiği, üç reaksiyon tekeri
    const nodeMat = () => new T.MeshBasicMaterial({ toneMapped: false });
    const innerNodes = [
      { node: 6, name: "Batarya", mat: nodeMat(), pos: V3(0, 0, 0.128) },
      { node: 7, name: "OBC", mat: nodeMat(), pos: V3(0, 0, 0.058) },
      { node: 8, name: "Faydalı yük", mat: nodeMat(), pos: V3(0, 0.035, -0.105) },
      { node: 9, name: "Tekerler", mat: nodeMat(), pos: V3(0, 0, -0.002) },
    ];
    box(inner, 0.07, 0.17, 0.06, 0, 0, 0.128, innerNodes[0].mat);
    for (let k = 0; k < 4; k++) box(inner, 0.08, 0.09, 0.006, 0, 0, 0.04 + k * 0.012, innerNodes[1].mat);
    cyl(inner, 0.04, 0.15, "z", 0, 0.035, -0.105, innerNodes[2].mat);
    const wheels = [["x", 0, -0.062, -0.002], ["y", 0, 0.062, -0.002], ["z", 0, 0, -0.002]].map(([axis, x, y, z]) => {
      const g = new T.Group();
      g.position.set(x, y, z);
      const disc = new T.Mesh(new T.CylinderGeometry(0.023, 0.023, 0.012, 32), innerNodes[3].mat);
      const mark = new T.Mesh(new T.BoxGeometry(0.008, 0.0125, 0.02), new T.MeshBasicMaterial({ color: 0x15171c, toneMapped: false }));
      mark.position.set(0.012, 0, 0);
      const spin = new T.Group();
      spin.add(disc, mark);
      if (axis === "z") g.rotation.x = Math.PI / 2;
      if (axis === "x") g.rotation.z = -Math.PI / 2;
      g.add(spin);
      inner.add(g);
      return spin; // kendi Y ekseni etrafında döner
    });
    // düz renkli parçaların biçimi okunabilsin diye kenar çizgileri
    const edgeMat = new T.LineBasicMaterial({ color: 0x0a0c10, toneMapped: false });
    inner.traverse((o) => {
      o.castShadow = false; o.receiveShadow = false;
      if (o.isMesh && o.geometry.type !== "CylinderGeometry") o.add(new T.LineSegments(new T.EdgesGeometry(o.geometry), edgeMat));
      if (o.isMesh && o.geometry.type === "CylinderGeometry") o.add(new T.LineSegments(new T.EdgesGeometry(o.geometry, 40), edgeMat));
    });

    // ---- etkiler: görüntüleme konisi, verici halkaları
    const cone = new T.Mesh(new T.ConeGeometry(1.5, 16, 48, 1, true),
      new T.MeshBasicMaterial({ color: 0x9fd0ff, transparent: true, opacity: 0.15, blending: T.AdditiveBlending, depthWrite: false, side: T.DoubleSide }));
    cone.rotation.x = Math.PI / 2; // tepe +Z'ye: tepe kamera ağzında, taban −Z yönünde
    cone.position.set(0, 0.04, -HZ - 8);
    sat.add(cone);
    const rings = [0, 1, 2].map(() => {
      const m = new T.Mesh(new T.TorusGeometry(1, 0.012, 8, 72),
        new T.MeshBasicMaterial({ color: 0x8fe3b8, transparent: true, blending: T.AdditiveBlending, depthWrite: false }));
      sceneB.add(m);
      return m;
    });
    let ringPhase = 0;

    // ---- yön okları ve etiketler
    const guides = new T.Group(), triad = new T.Group();
    sceneB.add(guides);
    sat.add(triad);
    guides.visible = triad.visible = false;
    const arrow = (parent, color, len) => { const a = new T.ArrowHelper(V3(1, 0, 0), V3(), len, color, 0.05, 0.022); parent.add(a); return a; };
    const aSun = arrow(guides, 0xffc24a, 0.5), aNadir = arrow(guides, 0x7fd0ff, 0.5), aVel = arrow(guides, 0xffffff, 0.5);
    const triadSpec = [[V3(1, 0, 0), "+X"], [V3(0, 1, 0), "+Y"], [V3(0, 0, 1), "+Z · güneş panelleri"], [V3(0, 0, -1), "−Z · kamera"]];
    for (const [dir] of triadSpec) arrow(triad, 0x9aa6b8, 0.33).setDirection(dir);

    const labels = [];
    const addLabel = (group) => {
      const el = document.createElement("span");
      el.className = "s-label";
      el.hidden = true;
      if (labelLayer) labelLayer.append(el);
      const l = { el, group, pos: V3(), text: "" };
      labels.push(l);
      return l;
    };
    const lblSun = addLabel("guides"), lblNadir = addLabel("guides"), lblVel = addLabel("guides");
    lblSun.text = "Güneş"; lblNadir.text = "nadir (Dünya)"; lblVel.text = "hız";
    const lblTriad = triadSpec.map(([, text]) => { const l = addLabel("guides"); l.text = text; return l; });
    const lblNodes = innerNodes.map(() => addLabel("thermal"));
    const lblSat = addLabel("orbit");
    lblSat.text = "uydu";

    // ================================================================ durum ve denetim
    const view = { mode: "chase", thermal: false, guides: false };
    const camState = { chase: { az: -0.72, el: 0.3, dist: 1.05 }, orbit: { az: 0.6, el: 0.42, dist: 27 } };
    let lastInteract = -1e9, wallClock = 0, orbitAimed = false;
    let light = 1; // 1 güneşte, 0 tutulmada (yumuşatılmış)
    const st = { r: V3(6.871, 0, 0), v: V3(0, 1, 0), q: new T.Quaternion(), t: 0, imaging: false, tx: false };
    const up = V3(), xhat = V3(), yhat = V3(), tmp = V3(), tmp2 = V3(), mat4 = new T.Matrix4();
    const rampColors = RAMP.map((h) => new T.Color(h));
    const tColor = (celsius, out) => {
      const f = Math.max(0, Math.min(1, (celsius - T_LO) / (T_HI - T_LO))) * (rampColors.length - 1);
      const k = Math.min(rampColors.length - 2, Math.floor(f));
      return out.copy(rampColors[k]).lerp(rampColors[k + 1], f - k);
    };
    const num = (v) => v.toLocaleString("tr-TR", { minimumFractionDigits: 1, maximumFractionDigits: 1 });

    const api = {
      dirty: true,
      rampCss: `linear-gradient(90deg, ${RAMP.join(", ")})`,
      range: [T_LO, T_HI],
      setSize() {
        const w = canvas.clientWidth, h = canvas.clientHeight;
        if (!w || !h) return;
        renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
        renderer.setSize(w, h, false);
        camA.aspect = camB.aspect = w / h;
      },
      setView(mode) { view.mode = mode; },
      setThermal(on) {
        view.thermal = on;
        skin.visible = !on;
        inner.visible = on;
        core.material = on ? thermalFace : faceMats;
        core.castShadow = !on;
      },
      setGuides(on) { view.guides = on; guides.visible = triad.visible = on; },
      zoom(factor) {
        const c = camState[view.mode === "orbit" ? "orbit" : "chase"];
        const [lo, hi] = view.mode === "orbit" ? [10, 90] : [0.55, 9];
        c.dist = Math.max(lo, Math.min(hi, c.dist * factor));
        lastInteract = wallClock;
      },
      rotate(dAz, dEl) {
        const c = camState[view.mode === "orbit" ? "orbit" : "chase"];
        c.az += dAz;
        c.el = Math.max(-1.35, Math.min(1.35, c.el + dEl));
        lastInteract = wallClock;
      },
      /* s: { r, v (m, m/s; ECI), sun (birim), q [w,x,y,z] gövde->ECI, eclipse 0..1, t (s), imaging, tx, temps[10] (°C), wheels[3] (rad/s) } */
      update(s, dt) {
        wallClock += dt;
        const rn = Math.hypot(s.r[0], s.r[1], s.r[2]) || 1;
        st.r.set(s.r[0], s.r[1], s.r[2]).multiplyScalar(1e-6); // m -> Mm
        st.v.set(s.v[0], s.v[1], s.v[2]);
        st.q.set(s.q[1], s.q[2], s.q[3], s.q[0]).normalize();
        st.t = s.t; st.imaging = s.imaging; st.tx = s.tx;
        sunDir.set(s.sun[0], s.sun[1], s.sun[2]).normalize();
        light += (1 - s.eclipse - light) * Math.min(1, dt * 3.5);
        up.copy(st.r).normalize();
        xhat.copy(st.v).addScaledVector(up, -st.v.dot(up)).normalize();
        yhat.crossVectors(up, xhat);

        if (!orbitAimed) { // yörünge görünümü ilk açılışta gündüz yüzüne, gün-gece çizgisi görünecek açıdan baksın
          camState.orbit.az = Math.atan2(sunDir.y, sunDir.x) + 0.75;
          camState.orbit.el = 0.38;
          orbitAimed = true;
        }
        earthSpin.rotation.z = 1.3 + OMEGA_E * s.t;
        earthMat.uniforms.cloudShift.value = (s.t * 6e-7) % 1;
        sunSprite.position.copy(sunDir).multiplyScalar(1500);
        sat.quaternion.copy(st.q);
        sunLight.position.copy(sunDir).multiplyScalar(4);
        sunLight.intensity = 3.4 * light;
        fill.intensity = 0.05 + 0.5 * (1 - light); // tutulmada model seçilebilsin diye soğuk dolgu ışığı

        // çevre haritası: güneş ya da Dünya yönü ~1,5° değişince (ya da tutulma geçişinde) yeniden üretilir
        tmp.copy(up).negate();
        if (wallClock - envAt > 0.12 && (envSun.dot(sunDir) < 0.9996 || envEarth.dot(tmp) < 0.9996 || Math.abs(envLight - light) > 0.04 || !envTarget)) {
          envUniforms.earthDir.value.copy(tmp);
          envUniforms.rr.value = (rn * 1e-6) / R_E;
          const next = pmrem.fromScene(envScene, 0, 0.1, 50);
          if (envTarget) envTarget.dispose();
          envTarget = next;
          sceneB.environment = next.texture;
          envSun.copy(sunDir); envEarth.copy(tmp); envLight = light; envAt = wallClock;
        }

        // ısıl görünüm
        if (view.thermal && s.temps) {
          for (let f = 0; f < 6; f++) tColor(s.temps[f], thermalFace[f].color);
          innerNodes.forEach((n, k) => {
            tColor(s.temps[n.node], n.mat.color);
            lblNodes[k].text = `${n.name} ${num(s.temps[n.node])} °C`;
          });
        }
        if (s.wheels && !reducedMotion) wheels.forEach((w, k) => { w.rotation.y += Math.max(-12, Math.min(12, s.wheels[k] * 0.02)) * dt; });

        // etkiler
        cone.visible = st.imaging && !view.thermal;
        ringPhase = (ringPhase + dt * 0.45) % 1;
        rings.forEach((ring, k) => {
          ring.visible = st.tx;
          if (!st.tx) return;
          const f = (ringPhase + k / 3) % 1, d = 0.25 + f * 3.2;
          ring.position.copy(up).multiplyScalar(-d);
          ring.quaternion.setFromUnitVectors(tmp2.set(0, 0, 1), tmp);
          ring.scale.setScalar(0.06 + d * 0.22);
          ring.material.opacity = 0.55 * (1 - f);
        });
        // yer izi: kamera ekseninin Dünya'yı kestiği nokta
        tmp.set(0, 0, -1).applyQuaternion(st.q);
        const b = st.r.dot(tmp), disc = b * b - (st.r.lengthSq() - R_E * R_E);
        footprint.visible = st.imaging && disc > 0 && b < 0;
        if (footprint.visible) {
          tmp2.copy(st.r).addScaledVector(tmp, -b - Math.sqrt(disc));
          footprint.position.copy(tmp2).multiplyScalar(1.0015);
          footprint.lookAt(tmp2.multiplyScalar(2));
        }
        if (view.guides) {
          aSun.setDirection(sunDir);
          aNadir.setDirection(tmp.copy(up).negate());
          aVel.setDirection(xhat);
        }
      },
      render(dt) {
        const orbit = view.mode === "orbit", payload = view.mode === "payload";
        if (!reducedMotion && wallClock - lastInteract > 8 && !payload) camState[orbit ? "orbit" : "chase"].az += dt * (orbit ? 0.012 : 0.02);
        const c = camState[orbit ? "orbit" : "chase"];
        if (orbit) {
          camA.fov = 38;
          camA.up.set(0, 0, 1);
          camA.position.set(Math.cos(c.el) * Math.cos(c.az), Math.cos(c.el) * Math.sin(c.az), Math.sin(c.el))
            .multiplyScalar(c.dist * Math.max(1, 1.1 / camA.aspect));
          camA.lookAt(0, 0, 0);
        } else if (payload) {
          // faydalı yük kamerası: gövde −Z boyunca bakar, görüntünün üstü gövde +X
          camA.fov = 58;
          camA.position.copy(st.r);
          tmp.set(0, 0, -1).applyQuaternion(st.q).add(st.r);
          camA.up.set(1, 0, 0).applyQuaternion(st.q);
          camA.lookAt(tmp);
        } else {
          // takip kamerası: yörünge çerçevesinde (Dünya aşağıda), uydunun çevresinde döner
          camB.fov = camA.fov = 38;
          tmp.copy(xhat).multiplyScalar(-Math.cos(c.el) * Math.cos(c.az)).addScaledVector(yhat, Math.cos(c.el) * Math.sin(c.az)).addScaledVector(up, Math.sin(c.el));
          const dist = c.dist * Math.max(1, 1.25 / camB.aspect); // dar ekranda uydu kadraja sığsın
          camB.position.copy(tmp).multiplyScalar(dist);
          camB.up.copy(up);
          camB.lookAt(tmp2.copy(up).multiplyScalar(-0.1 * dist));
          camB.updateProjectionMatrix();
          camB.updateMatrixWorld();
          camA.position.copy(st.r);
          camA.quaternion.copy(camB.quaternion);
        }
        camA.updateProjectionMatrix();
        camA.updateMatrixWorld();

        orbitLine.visible = marker.visible = orbit;
        if (orbit) {
          const rad = st.r.length();
          mat4.makeBasis(tmp.copy(up).multiplyScalar(rad), tmp2.copy(xhat).multiplyScalar(rad), yhat);
          orbitLine.matrix.copy(mat4);
          marker.position.copy(st.r);
        }
        renderer.clear();
        renderer.render(sceneA, camA);
        if (!orbit && !payload) {
          renderer.clearDepth();
          renderer.render(sceneB, camB);
        }
        // etiketler
        const w = canvas.clientWidth, h = canvas.clientHeight;
        const chase = !orbit && !payload;
        const place = (l, cam, on) => {
          if (on) {
            tmp.copy(l.pos).project(cam);
            on = tmp.z < 1 && Math.abs(tmp.x) < 1.05 && Math.abs(tmp.y) < 1.05;
          }
          if (l.el.hidden === on) l.el.hidden = !on;
          if (!on) return;
          if (l.el.textContent !== l.text) l.el.textContent = l.text;
          l.el.style.transform = `translate(-50%, -50%) translate(${((tmp.x + 1) * w) / 2}px, ${((1 - tmp.y) * h) / 2}px)`;
        };
        const g = chase && view.guides;
        lblSun.pos.copy(sunDir).multiplyScalar(0.56);
        lblNadir.pos.copy(up).multiplyScalar(-0.56);
        lblVel.pos.copy(xhat).multiplyScalar(0.56);
        place(lblSun, camB, g); place(lblNadir, camB, g); place(lblVel, camB, g);
        lblTriad.forEach((l, k) => { l.pos.copy(triadSpec[k][0]).multiplyScalar(0.37).applyQuaternion(st.q); place(l, camB, g); });
        lblNodes.forEach((l, k) => {
          // gövdenin iki yanına, üst üste binmeyecek şekilde taşı (kamera sağ/yukarı eksenlerinde)
          l.pos.set(0, 0, 0).addScaledVector(tmp2.set(k % 2 ? 1 : -1, 0, 0).applyQuaternion(camB.quaternion), 0.3)
            .addScaledVector(tmp2.set(0, 1, 0).applyQuaternion(camB.quaternion), k < 2 ? 0.07 : -0.07);
          place(l, camB, chase && view.thermal);
        });
        lblSat.pos.copy(st.r).addScaledVector(up, 0.9);
        place(lblSat, camA, orbit);
      },
    };

    // ---- etkileşim: sürükle = döndür, iki parmak / Ctrl+tekerlek / +− = yakınlaştır, ok tuşları = döndür
    const pointers = new Map();
    let pinch = 0;
    canvas.addEventListener("pointerdown", (e) => {
      pointers.set(e.pointerId, [e.clientX, e.clientY]);
      canvas.setPointerCapture(e.pointerId);
      if (pointers.size === 2) { const [a, b2] = [...pointers.values()]; pinch = Math.hypot(a[0] - b2[0], a[1] - b2[1]); }
    });
    canvas.addEventListener("pointermove", (e) => {
      const p = pointers.get(e.pointerId);
      if (!p) return;
      const dx = e.clientX - p[0], dy = e.clientY - p[1];
      p[0] = e.clientX; p[1] = e.clientY;
      if (pointers.size === 1) api.rotate(-dx * 0.006, dy * 0.005);
      else if (pointers.size === 2) {
        const [a, b2] = [...pointers.values()];
        const dist = Math.hypot(a[0] - b2[0], a[1] - b2[1]);
        if (pinch > 0 && dist > 0) api.zoom(pinch / dist);
        pinch = dist;
      }
    });
    const release = (e) => { pointers.delete(e.pointerId); pinch = 0; };
    canvas.addEventListener("pointerup", release);
    canvas.addEventListener("pointercancel", release);
    canvas.addEventListener("wheel", (e) => {
      if (!e.ctrlKey && !e.metaKey) return; // sayfa kaydırmasını engelleme
      e.preventDefault();
      api.zoom(Math.exp(e.deltaY * 0.0015));
    }, { passive: false });
    canvas.addEventListener("keydown", (e) => {
      const k = e.key;
      if (k === "ArrowLeft") api.rotate(-0.08, 0);
      else if (k === "ArrowRight") api.rotate(0.08, 0);
      else if (k === "ArrowUp") api.rotate(0, 0.06);
      else if (k === "ArrowDown") api.rotate(0, -0.06);
      else if (k === "+" || k === "=") api.zoom(0.85);
      else if (k === "-" || k === "_") api.zoom(1.18);
      else return;
      e.preventDefault();
    });
    canvas.addEventListener("webglcontextlost", (e) => { e.preventDefault(); if (opts.onLost) opts.onLost(); });

    api.setSize();
    return api;
  }
  return { create };
})();
