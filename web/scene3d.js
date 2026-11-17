/* SatOOD canlı simülatör — üç boyutlu sahne (three.js).

   Sahne yalnız çizer; hiçbir şeyi kendisi hesaplamaz. Konum, hız, güneş yönü, yönelim kuaterniyonu, tutulma,
   sıcaklıklar ve teker hızları simülatör çekirdeğinden (web/src/satood_wasm.cc) gelir.

   İki sahne, tek kamera yönelimi:
     A (uzay)  : Dünya, atmosfer, yıldızlar, Güneş. Birim megametre (1 = 1000 km), eksenler ECI.
     B (uydu)  : uydu modeli, birim metre, uydu orijinde, eksenler yine ECI.
   Dünya'nın yarıçapı 6371 km, uydu 0,37 m: tek sahnede kayan nokta duyarlığı yetmez. Önce A çizilir, derinlik
   tamponu temizlenir, aynı bakış yönüyle B çizilir.

   Uydu geometrisi kopya sayılardan değil simülatörün kendisinden gelir (opts.geometry; app.js bunu WASM
   arayüzünden okur): gövde kutusu ısıl modelin yüz alanlarından türetilir (0,100 × 0,226 × 0,366 m), her paneldeki
   hücre sayısı EPS'in aktif hücre alanından (16 / 8 / 8 / 2 × 6 adet 30,18 cm² hücre), panelin yüzü EPS'in panel
   normalinden. Kamera −Z'de (ADCS boresight), güneşe çevrilen eksen +Z. Antenlerin, sensörlerin ve merceğin yeri
   modellerde yoktur; 6U gövdeye göre elle yerleştirildi. Bu varsayımları tests/cpp/test_web_api.cc sınar. */
"use strict";
window.SatScene = (() => {
  const R_E = 6.371; // Mm
  const OMEGA_E = 7.2921159e-5; // rad/s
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
    uniform sampler2D dayMap, nightMap, maskMap, cloudMap; uniform vec3 sunDir; uniform float cloudShift, sunGain;
    varying vec2 vUv; varying vec3 vN; varying vec3 vP; varying vec3 vObj;
    ${NOISE}
    void main(){
      vec3 N = normalize(vN), V = normalize(cameraPosition - vP);
      float ndl = dot(N, sunDir), d = max(ndl, 0.0);
      float water = texture2D(maskMap, vUv).g;
      float c0 = texture2D(cloudMap, vUv + vec2(cloudShift, 0.0)).r;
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
    const geo = opts.geometry; // { faceArea[6] (m², +X −X +Y −Y +Z −Z), panels[4]: { area (m²), normal[3] } }
    if (!geo || !geo.faceArea || geo.faceArea.length < 6 || !geo.panels || geo.panels.length < 4) {
      console.warn("SatScene: uydu geometrisi verilmedi (opts.geometry)");
      return null;
    }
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
    // Gövde yarı boyutları (m), yüz alanlarından: Ax = 4·HY·HZ, Ay = 4·HX·HZ, Az = 4·HX·HY.
    const HX = Math.sqrt((geo.faceArea[2] * geo.faceArea[4]) / geo.faceArea[0]) / 2;
    const HY = Math.sqrt((geo.faceArea[0] * geo.faceArea[4]) / geo.faceArea[2]) / 2;
    const HZ = Math.sqrt((geo.faceArea[0] * geo.faceArea[2]) / geo.faceArea[4]) / 2;
    if (Math.abs(HX - 0.05) + Math.abs(HY - 0.113) + Math.abs(HZ - 0.183) > 1.5e-3)
      console.warn("SatScene: gövde 6U başvuru gövdesinden farklı; elle yerleştirilen donanım (anten, sensör, mercek) gözden geçirilmeli");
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

    const dayMap = load("earth_day.jpg", true), nightMap = load("earth_night.jpg", true), maskMap = load("earth_masks.jpg", false),
          cloudMap = load("earth_clouds.jpg", false);
    for (const t of [dayMap, nightMap, maskMap, cloudMap]) t.wrapS = T.RepeatWrapping;
    const earthMat = new T.ShaderMaterial({
      uniforms: { dayMap: { value: dayMap }, nightMap: { value: nightMap }, maskMap: { value: maskMap }, cloudMap: { value: cloudMap }, sunDir: { value: sunDir },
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

    // gök küresi: Samanyolu panoraması (bandı kürenin ekvatorunda); kürenin kutbu gökada kutbuna çevrilir.
    // Dokudan nokta yıldızlar ayıklandı (2K doku büyütülünce leke olur); keskin yıldızlar ayrıca nokta olarak çizilir: tohumlu sözde rastgele (her açılışta aynı gök), aynı bant boyunca yoğunlaşır.
    {
      const sky = new T.Mesh(new T.SphereGeometry(1900, 48, 24),
        new T.MeshBasicMaterial({ map: load("sky.jpg", true), side: T.BackSide, depthWrite: false, color: 0x5c6068 }));
      sky.quaternion.setFromUnitVectors(V3(0, 1, 0), V3(0.47, -0.2, 0.86).normalize());
      sky.renderOrder = -1;
      sceneA.add(sky);
    }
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
    load("anodized.jpg", true, (tex) => { // fırçalanmış siyah eloksal: doku koyu, renk çarpanı eski tonu korur
      tex.wrapS = tex.wrapT = T.MirroredRepeatWrapping; mStruct.map = tex; mStruct.color.setRGB(1.5, 1.6, 1.8); mStruct.needsUpdate = true;
    });
    const mPcb = new T.MeshStandardMaterial({ color: 0x0f1310, metalness: 0.25, roughness: 0.6 });
    const mRad = new T.MeshStandardMaterial({ color: 0xe9ebee, metalness: 0.0, roughness: 0.5 });
    load("radiator.jpg", true, (tex) => { mRad.map = tex; mRad.color.set(0xffffff); mRad.needsUpdate = true; });
    const mBlack = new T.MeshStandardMaterial({ color: 0x08090b, metalness: 0.3, roughness: 0.75 });
    const mTape = new T.MeshStandardMaterial({ color: 0xcbb36a, metalness: 0.95, roughness: 0.3 });
    const mSteel = new T.MeshStandardMaterial({ color: 0xb9bcc2, metalness: 1.0, roughness: 0.32 });
    const mSubstrate = new T.MeshStandardMaterial({ color: 0x0b0c0f, metalness: 0.1, roughness: 0.55 }); // panel alt katmanı (siyah FR-4)
    const mWingBack = new T.MeshStandardMaterial({ color: 0x4a3312, metalness: 0.55, roughness: 0.42 }); // kanat arkası: kapton kaplı
    const mInside = new T.MeshStandardMaterial({ color: 0x030304, metalness: 0.0, roughness: 0.95, side: T.BackSide }); // perde içleri
    // mercek ön elemanı: yansıma önleyici kaplamanın mor-yeşil yanardönerliği
    const mLens = new T.MeshPhysicalMaterial({ color: 0x04050a, metalness: 0.6, roughness: 0.03, clearcoat: 1, clearcoatRoughness: 0.02,
      iridescence: 1, iridescenceIOR: 1.9, iridescenceThicknessRange: [240, 460] });
    const mPatch = new T.MeshStandardMaterial({ color: 0xdcdcd6, metalness: 0.0, roughness: 0.45 });
    const mCopper = new T.MeshStandardMaterial({ color: 0xc98a4b, metalness: 1.0, roughness: 0.3 });
    const mGlass = new T.MeshPhysicalMaterial({ color: 0x070d24, metalness: 0.85, roughness: 0.04, clearcoat: 1, clearcoatRoughness: 0.03 });
    // çok katmanlı yalıtım (altın kapton folyo): doku her yüzün boyuna göre döşenir, aynı doku kabartma olarak da kullanılır
    const mliUsers = [];
    const mli = (w, h) => {
      const m = new T.MeshStandardMaterial({ color: 0xffcf78, metalness: 0.8, roughness: 0.34, flatShading: true });
      mliUsers.push({ m, w, h });
      return m;
    };
    load("mli_gold.jpg", true, (tex) => {
      for (const u of mliUsers) {
        const a = tex.clone(), b = tex.clone();
        for (const t of [a, b]) { t.wrapS = t.wrapT = T.MirroredRepeatWrapping; t.repeat.set(u.w / 0.15, u.h / 0.15); t.needsUpdate = true; }
        b.colorSpace = T.NoColorSpace;
        u.m.map = a; u.m.bumpMap = b; u.m.bumpScale = 1.4; u.m.color.set(0xffffff);
        u.m.needsUpdate = true;
      }
    });
    // güneş hücreleri: tek hücrelik kesintisiz karo (aralıklar karo kenarında). Hücre levhalarının UV'si hücre
    // sayısıyla ölçeklenir (aşağıda cellSheet), bu yüzden tek malzeme bütün panellere yeter.
    const mCells = new T.MeshPhysicalMaterial({ color: 0x141c4a, metalness: 0.0, roughness: 0.38, clearcoat: 0.55, clearcoatRoughness: 0.12 });
    load("solar_cell.jpg", true, (tex) => {
      tex.wrapS = tex.wrapT = T.RepeatWrapping;
      mCells.map = tex; mCells.color.setRGB(1.9, 2.0, 2.5); mCells.needsUpdate = true; // doku koyu lacivert; güneşte mavi okunması için çarpan
    });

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
    // buruşuk yalıtım örtüsü: düzlemin iç köşeleri rastgele kabartılır (kenarlar yüzeye bantlı kalır), düz gölgeleme
    // kırışıkları yüzey yüzey yansıtır. Tohum sabit: her açılışta aynı örtü. Düzlem +Z'ye bakar; rot ile yüze çevrilir.
    let foilSeed = 7;
    const foil = (w, h, x, y, z, rot) => {
      const nx = Math.max(4, Math.round(w / 0.009)), ny = Math.max(4, Math.round(h / 0.009));
      const g = new T.PlaneGeometry(w, h, nx, ny), pos = g.attributes.position;
      for (let k = 0; k < pos.count; k++) {
        foilSeed = (foilSeed * 1664525 + 1013904223) >>> 0;
        const i = k % (nx + 1), j = Math.floor(k / (nx + 1));
        const edge = i === 0 || j === 0 || i === nx || j === ny;
        const jit = 0.0022 * (foilSeed / 4294967296 - 0.5);
        pos.setXYZ(k, pos.getX(k) + (edge ? 0 : jit), pos.getY(k) - (edge ? 0 : jit * 0.7), edge ? 0 : 0.0004 + 0.0019 * ((foilSeed >>> 8) % 1000) / 1000);
      }
      g.computeVertexNormals();
      const m = shadowed(new T.Mesh(g, mli(w, h)));
      m.position.set(x, y, z);
      if (rot) m.rotation.set(rot[0], rot[1], rot[2]);
      skin.add(m);
      return m;
    };
    // vidalar: tek örnekli çizim (InstancedMesh); eksen = vida başının baktığı yön
    const screws = [];
    const screw = (x, y, z, axis, r = 0.0017) => screws.push({ x, y, z, axis, r });
    // hafif kavisli şerit (ölçü şeridi anten): uzunluk yerel Y boyunca, uca doğru yerel Z'de sarkma
    const tape = (len, x, y, z, dir, droop) => {
      const g = new T.BoxGeometry(0.006, len, 0.0005, 1, 20, 1), pos = g.attributes.position;
      for (let k = 0; k < pos.count; k++) {
        const u = pos.getY(k) / len + 0.5;
        pos.setZ(k, pos.getZ(k) + droop * u * u);
      }
      g.computeVertexNormals();
      const m = shadowed(new T.Mesh(g, mTape));
      m.scale.y = dir;
      m.position.set(x, y + (dir * len) / 2, z);
      skin.add(m);
      box(skin, 0.012, 0.008, 0.005, x, y + dir * 0.002, z, mStruct); // anten kökü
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
    for (const sx of [-1, 1]) for (const sy of [-1, 1]) for (let k = -4; k <= 4; k++) {
      screw(sx * (HX + 0.0013), sy * (HY - 0.003), k * 0.04, sx > 0 ? "+x" : "-x");
      screw(sx * (HX - 0.003), sy * (HY + 0.0013), k * 0.04 + 0.02 * (Math.abs(k) < 4), sy > 0 ? "+y" : "-y");
    }
    // ---- güneş panelleri: yüzü ve hücre sayısı simülatörün panel normalinden ve aktif hücre alanından
    // Hücre: Azur 3G30C, 4 × 8 cm, 30,18 cm² (EPS_MODEL §3). Adım = hücre + aralık; karo bir adımı kaplar.
    const CELL_AREA = 30.18e-4, PITCH_W = 0.0405, PITCH_L = 0.0805;
    const RAIL_IN = 0.00725; // rayın iç kenarı yüz kenarından bu kadar içeride
    const AXES = [V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)], half = [HX, HY, HZ];
    const cellCount = (area) => Math.round(area / CELL_AREA);
    const axisOf = (n) => {
      const a = [0, 1, 2].reduce((m, k) => (Math.abs(n[k]) > Math.abs(n[m]) ? k : m), 0);
      return { a, sign: n[a] < 0 ? -1 : 1 };
    };
    // n hücre, `across` genişliğine sığan en çok sütunla ve yarım satır kalmayacak biçimde dizilir
    const layout = (n, across) => {
      let cols = Math.max(1, Math.floor(across / PITCH_W));
      while (cols > 1 && n % cols) cols--;
      return { cols, rows: n / cols };
    };
    // Hücre levhası: merkezi c (yüzeyde), hücrelerin uzun kenarı `up` boyunca; altında kenarı görünen siyah alt
    // katman, köşelerinde vida. UV hücre sayısıyla ölçeklenir: karo başına bir hücre.
    const cellSheet = (c, up, normal, cols, rows, margin = 0.003) => {
      const right = V3().crossVectors(up, normal);
      const q = new T.Quaternion().setFromRotationMatrix(new T.Matrix4().makeBasis(right, up, normal));
      const w = cols * PITCH_W, l = rows * PITCH_L;
      const sub = shadowed(new T.Mesh(new T.BoxGeometry(w + 2 * margin, l + 2 * margin, 0.0012), mSubstrate));
      sub.quaternion.copy(q);
      sub.position.copy(c).addScaledVector(normal, 0.0006);
      const g = new T.PlaneGeometry(w, l), uv = g.attributes.uv;
      for (let k = 0; k < uv.count; k++) uv.setXY(k, uv.getX(k) * cols, uv.getY(k) * rows);
      const sheet = shadowed(new T.Mesh(g, mCells));
      sheet.quaternion.copy(q);
      sheet.position.copy(c).addScaledVector(normal, 0.00135);
      skin.add(sub, sheet);
      const { a, sign } = axisOf(normal.toArray());
      for (const sr of [-1, 1]) for (const su of [-1, 1]) {
        const v = c.clone().addScaledVector(right, sr * (w / 2 + margin / 2)).addScaledVector(up, su * (l / 2 + margin / 2))
          .addScaledVector(normal, 0.0013);
        screw(v.x, v.y, v.z, (sign > 0 ? "+" : "-") + "xyz"[a], 0.0011);
      }
      return { w, l };
    };
    // gövdeye yapışık paneller (arayüz sırası: +X, +Y, −Y): yüzün ray arasında kalan bölümüne, üst kenara yaslı
    let zUnderPanel = -HZ + RAIL_IN; // +X panelinin alt kenarı: güneş sensörü altındaki şeride yerleşir
    geo.panels.slice(0, 3).forEach((panel, i) => {
      const { a, sign } = axisOf(panel.normal);
      if (a === 2) { console.warn(`SatScene: panel ${i} uç yüzde; gövde paneli olarak çizilemedi`); return; }
      const n = cellCount(panel.area), { cols, rows } = layout(n, 2 * (half[1 - a] - RAIL_IN));
      const l = rows * PITCH_L, room = 2 * (HZ - RAIL_IN);
      if (l + 0.006 > room) console.warn(`SatScene: panel ${i} (${n} hücre) yüze sığmıyor`);
      const zc = HZ - RAIL_IN - 0.0035 - l / 2;
      const normal = AXES[a].clone().multiplyScalar(sign), c = normal.clone().multiplyScalar(half[a]);
      c.z = zc;
      cellSheet(c, AXES[2], normal, cols, rows);
      if (i === 0) zUnderPanel = zc - l / 2 - 0.003;
    });
    // +X: güneş sensörü, panelin altındaki şeritte
    {
      const zs = (zUnderPanel - HZ + RAIL_IN) / 2;
      box(skin, 0.003, 0.018, 0.018, HX + 0.0015, 0.06, zs, mBlack);
      box(skin, 0.0034, 0.01, 0.01, HX + 0.0017, 0.06, zs, mGlass);
    }
    // −X: radyatör (beyaz), altında yalıtım, yıldız izleyici
    box(skin, 0.0012, 0.2, 0.2, -HX - 0.0006, 0, 0.07, mRad);
    for (const sy of [-1, 1]) for (const zz of [-0.022, 0.07, 0.162]) screw(-HX - 0.0013, sy * 0.092, zz, "-x", 0.0014);
    foil(0.13, 0.2, -HX - 0.0006, 0, -0.105, [0, -Math.PI / 2, 0]);
    // yıldız izleyici: dışa doğru genişleyen ışık perdesi (içi mat siyah, içinde bir halka), flanş ve mercek
    {
      const baffle = (mat) => {
        const m = shadowed(new T.Mesh(new T.CylinderGeometry(0.023, 0.0155, 0.052, 48, 1, true), mat));
        m.rotation.z = Math.PI / 2;
        m.position.set(-HX - 0.028, -0.045, -0.105);
        skin.add(m);
      };
      baffle(mBlack); baffle(mInside);
      const vane = new T.Mesh(new T.RingGeometry(0.0125, 0.0195, 48), mBlack);
      vane.rotation.y = -Math.PI / 2;
      vane.position.set(-HX - 0.03, -0.045, -0.105);
      skin.add(vane);
      box(skin, 0.003, 0.044, 0.044, -HX - 0.0025, -0.045, -0.105, mStruct);
      for (const a of [-1, 1]) for (const b of [-1, 1]) screw(-HX - 0.0041, -0.045 + a * 0.018, -0.105 + b * 0.018, "-x", 0.0014);
      cyl(skin, 0.0145, 0.004, "x", -HX - 0.005, -0.045, -0.105, mLens);
    }
    // göbek bağlantısı (şarj/veri) ve kapağı
    box(skin, 0.004, 0.034, 0.014, -HX - 0.003, 0.056, -0.142, mStruct);
    box(skin, 0.0046, 0.026, 0.007, -HX - 0.003, 0.056, -0.142, mCopper);
    // +Z ucu (güneşe bakan): yalıtım, GPS anteni, güneş sensörü
    foil(0.086, 0.2, 0, 0, HZ + 0.0006);
    for (const a of [-1, 1]) for (const b of [-1, 1]) screw(a * 0.0105, 0.05 + b * 0.0105, HZ + 0.0051, "+z", 0.0011);
    box(skin, 0.026, 0.026, 0.004, 0, 0.05, HZ + 0.003, mPatch);
    box(skin, 0.014, 0.014, 0.0044, 0, 0.05, HZ + 0.0032, mCopper);
    box(skin, 0.02, 0.02, 0.003, 0, -0.05, HZ + 0.0025, mBlack);
    box(skin, 0.011, 0.011, 0.0034, 0, -0.05, HZ + 0.0027, mGlass);
    // −Z ucu: kamera (boresight −Z), S-bandı yama anteni, yalıtım
    foil(0.086, 0.2, 0, 0, -HZ - 0.0006, [Math.PI, 0, 0]);
    // kamera: kademeli mercek gövdesi, mat iç duvar, dışbükey ön eleman (kaplamalı cam), diyafram
    {
      const zc = -HZ;
      cyl(skin, 0.036, 0.034, "z", 0, 0.04, zc - 0.017, mBlack, true);
      const wall = new T.Mesh(new T.CylinderGeometry(0.0352, 0.0352, 0.034, 48, 1, true), mInside);
      wall.rotation.x = Math.PI / 2; wall.position.set(0, 0.04, zc - 0.017); skin.add(wall);
      cyl(skin, 0.0385, 0.006, "z", 0, 0.04, zc - 0.003, mStruct);      // flanş
      cyl(skin, 0.0372, 0.009, "z", 0, 0.04, zc - 0.016, mStruct, true); // odak halkası
      cyl(skin, 0.0378, 0.003, "z", 0, 0.04, zc - 0.0335, mStruct, true); // ön dudak
      for (let k = 0; k < 6; k++) screw(0.0362 * Math.cos(k * Math.PI / 3), 0.04 + 0.0362 * Math.sin(k * Math.PI / 3), zc - 0.0062, "-z", 0.0013);
      const ring = new T.Mesh(new T.RingGeometry(0.027, 0.0352, 48), mBlack); // ön elemanın tutucu halkası
      ring.rotation.x = Math.PI; ring.position.set(0, 0.04, zc - 0.0225); skin.add(ring);
      const R = 0.062, cap = Math.asin(0.0275 / R);
      const front = new T.Mesh(new T.SphereGeometry(R, 48, 12, 0, 2 * Math.PI, 0, cap), mLens);
      front.rotation.x = -Math.PI / 2; // küre kutbu (+Y) dışarıya, −Z'ye
      front.position.set(0, 0.04, zc - 0.0265 + R);
      skin.add(front);
    }
    box(skin, 0.036, 0.036, 0.004, 0, -0.06, -HZ - 0.003, mPatch);
    box(skin, 0.02, 0.02, 0.0044, 0, -0.06, -HZ - 0.0032, mCopper);
    // UHF şerit antenler (−Z ucunda, ±Y'ye açılır)
    tape(0.17, 0.034, HY, -HZ + 0.006, 1, -0.012);
    tape(0.17, -0.034, -HY, -HZ + 0.006, -1, -0.012);
    // Açılır kanatlar: +Z ucunda menteşeli iki eşit kanat; hücre sayısı simülatörün açılır dizisinden (arayüzde son
    // panel), yarısı her kanada. Kanat: kapton kaplı alt katman, üstünde hücre levhası ve kenar bandı; iki menteşe
    // (gövde ve kanat kulağı + pim) ve gövdeden kanada giden kablo demeti.
    {
      const dep = geo.panels[3], nDep = cellCount(dep.area), depAxis = axisOf(dep.normal);
      if (depAxis.a !== 2 || depAxis.sign < 0 || nDep % 2)
        console.warn("SatScene: açılır dizi +Z'ye bakan iki eşit kanat olarak çizilir; model bundan farklı");
      const wingW = 2 * HX - 0.002;
      const { cols, rows } = layout(Math.round(nDep / 2), wingW - 0.012);
      const wingL = rows * PITCH_L + 0.012;
      for (const s of [-1, 1]) {
        const yc = s * (HY + 0.008 + wingL / 2), zt = HZ;
        box(skin, wingW, wingL, 0.0024, 0, yc, zt - 0.0018, mWingBack);
        cellSheet(V3(0, yc, zt - 0.0006), V3(0, s, 0), AXES[2], cols, rows);
        for (const sx of [-1, 1]) box(skin, 0.0016, wingL, 0.0028, sx * (wingW / 2 + 0.0002), yc, zt - 0.0018, mTape);
        for (const sx of [-1, 1]) {
          cyl(skin, 0.0032, 0.022, "x", sx * 0.03, s * (HY + 0.004), zt - 0.0018, mSteel);          // pim
          box(skin, 0.014, 0.007, 0.0045, sx * 0.03, s * (HY - 0.0005), zt - 0.0012, mStruct);      // gövde kulağı
          box(skin, 0.014, 0.008, 0.0036, sx * 0.03, s * (HY + 0.0105), zt - 0.0018, mStruct);      // kanat kulağı
          screw(sx * 0.03, s * (HY - 0.0015), zt + 0.0011, "+z", 0.0012);
          screw(sx * 0.03, s * (HY + 0.0115), zt + 0.0001, "+z", 0.0012);
        }
        const curve = new T.CatmullRomCurve3([V3(0.004, s * (HY - 0.012), zt + 0.0015), V3(0.004, s * (HY + 0.002), zt + 0.0055),
          V3(0.004, s * (HY + 0.014), zt + 0.0022), V3(0.004, s * (HY + 0.022), zt + 0.0008)]);
        skin.add(shadowed(new T.Mesh(new T.TubeGeometry(curve, 16, 0.0011, 8), mBlack)));
      }
    }
    // vidalar: hepsi tek örnekli çizimle
    {
      const inst = new T.InstancedMesh(new T.CylinderGeometry(1, 1, 0.0009, 12), mSteel, screws.length);
      const o = new T.Object3D();
      screws.forEach((q, k) => {
        o.position.set(q.x, q.y, q.z);
        o.rotation.set(q.axis[1] === "z" ? Math.PI / 2 : 0, 0, q.axis[1] === "x" ? Math.PI / 2 : 0);
        o.scale.set(q.r, 1, q.r);
        o.updateMatrix();
        inst.setMatrixAt(k, o.matrix);
      });
      inst.castShadow = false; inst.receiveShadow = true;
      skin.add(inst);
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
