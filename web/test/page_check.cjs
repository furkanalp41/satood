// Sayfanın başsız tarayıcıda davranış denetimi (isteğe bağlı; playwright-core ve Chrome gerekir):
//   PLAYWRIGHT_CORE=/yol/playwright-core CHROME=/opt/google/chrome/chrome node web/test/page_check.cjs http://127.0.0.1:8791/index.html
// Denetlenenler: konsol hatası yok; masaüstü ve telefon genişliğinde yatay taşma yok; simülasyon ilerliyor;
// arıza formu ve senaryo bağlantısı uyduyu SAFE'e sokuyor; grafik üzerinde ipucu açılıyor; telemetri tablosu doluyor;
// üç boyutlu sahne (WebGL varsa) üç görünümde, ısıl görünümde ve yön oklarıyla hatasız çiziliyor ve boş değil;
// WebGL yoksa sahne yerine açıklama görünüyor ve sayfanın geri kalanı çalışıyor.
// WebGL için Chrome bayrakları makineye göre değişir: CHROME_ARGS="--use-gl=angle --use-angle=gl-egl --ignore-gpu-blocklist
// --disable-accelerated-video-decode" (sonuncusu kapak videosu için: donanım video çözme başsız kipte bağlamı düşürebiliyor)
// (varsayılan --disable-gpu ile WebGL'siz yol denenir).
const { chromium } = require(process.env.PLAYWRIGHT_CORE || "playwright-core");
const url = process.argv[2] || "http://127.0.0.1:8791/index.html";

(async () => {
  const browser = await chromium.launch({
    executablePath: process.env.CHROME || undefined,
    headless: true,
    args: ["--no-sandbox", ...(process.env.CHROME_ARGS ? process.env.CHROME_ARGS.split(/\s+/) : ["--disable-gpu"])],
  });
  const problems = [];
  const open = async (name, width, height, scheme, hash = "") => {
    const ctx = await browser.newContext({ viewport: { width, height }, colorScheme: scheme });
    const page = await ctx.newPage();
    page.on("console", (m) => { if (m.type() === "error") problems.push(`${name}: konsol hatası: ${m.text()}`); });
    page.on("pageerror", (e) => problems.push(`${name}: sayfa hatası: ${e.message}`));
    await page.goto(url + hash);
    await page.waitForFunction(() => window.satood && window.satood.state().len > 100, null, { timeout: 20000 });
    return { ctx, page };
  };
  const overflow = (page) => page.evaluate(() => document.documentElement.scrollWidth - document.documentElement.clientWidth);

  // 1) masaüstü: ilerliyor, arıza formu SAFE'e sokuyor, ipucu açılıyor
  {
    const { ctx, page } = await open("masaüstü", 1360, 900, "light");
    const t0 = (await page.evaluate(() => window.satood.state())).t;
    await page.waitForFunction((t) => window.satood.state().t > t, t0, { timeout: 8000 })
      .catch(() => problems.push("masaüstü: simülasyon 8 s içinde ilerlemedi"));
    if ((await overflow(page)) > 0) problems.push("masaüstü: yatay taşma");
    await page.click("#btn-run"); // duraklat
    await page.selectOption("#sel-fault", "tbatt");
    await page.click("#fault-form button[type=submit]");
    await page.evaluate(() => window.satood.advance(120));
    const st = await page.evaluate(() => window.satood.state());
    if (st.mode !== 2) problems.push(`masaüstü: termistör arızası SAFE'e sokmadı (mod ${st.mode})`);
    if ((await page.locator("#fault-list li button").count()) !== 1) problems.push("masaüstü: etkin arıza listede yok");
    const pill = await page.locator("#st-mode").getAttribute("data-state");
    await page.waitForTimeout(200);
    if ((await page.locator("#st-mode").getAttribute("data-state")) !== "safe") problems.push(`masaüstü: mod rozeti ${pill}`);
    const canvas = page.locator("#charts canvas").first();
    const box = await canvas.boundingBox();
    await page.mouse.move(box.x + box.width * 0.7, box.y + box.height * 0.5);
    await page.waitForTimeout(150);
    if (!(await page.locator("#charts .tooltip").first().isVisible())) problems.push("masaüstü: grafik ipucu açılmadı");
    await page.click("#btn-clear");
    if ((await page.locator("#fault-list li button").count()) !== 0) problems.push("masaüstü: arızalar kaldırılmadı");
    // üç boyutlu sahne
    const scene = await page.evaluate(() => window.satood.scene());
    if (scene) {
      // tuvalin ortasındaki bölge tek renk olmamalı (bir şey çizilmiş olmalı)
      const drawn = async () => {
        const shot = await page.locator("#scene").screenshot();
        return new Set(shot.subarray(0, 4000).toString("hex").match(/.{16}/g)).size > 20 && shot.length > 20000;
      };
      for (const view of ["orbit", "payload", "chase"]) {
        await page.click(`.seg button[data-view="${view}"]`);
        await page.waitForTimeout(700);
        if ((await page.locator("#stage").getAttribute("data-view")) !== view) problems.push(`sahne: ${view} görünümüne geçmedi`);
        if (!(await drawn())) problems.push(`sahne: ${view} görünümü boş`);
      }
      await page.click("#btn-thermal");
      await page.waitForTimeout(500);
      if (!(await page.locator("#thermal-legend").isVisible())) problems.push("sahne: ısıl gösterge açılmadı");
      const labels = await page.locator("#stage-labels .s-label:not([hidden])").allTextContents();
      if (labels.filter((t) => /°C/.test(t)).length !== 4) problems.push(`sahne: ısıl etiketler ${JSON.stringify(labels)}`);
      await page.click("#btn-thermal");
      await page.click("#btn-guides");
      await page.waitForTimeout(500);
      if ((await page.locator("#stage-labels .s-label:not([hidden])").count()) < 2) problems.push("sahne: yön oku etiketleri görünmüyor");
      await page.click("#btn-guides");
      const box2 = await page.locator("#scene").boundingBox();
      await page.mouse.move(box2.x + box2.width / 2, box2.y + box2.height / 2);
      await page.mouse.down();
      await page.mouse.move(box2.x + box2.width / 2 + 160, box2.y + box2.height / 2 + 40, { steps: 6 });
      await page.mouse.up();
      await page.click("#btn-zoom-in");
      await page.waitForTimeout(300);
    } else if (!(await page.locator("#stage-msg").isVisible())) {
      problems.push("sahne: WebGL yok ama açıklama görünmüyor");
    }
    console.log("sahne", scene ? "WebGL" : "yok (açıklama gösterildi)");
    console.log("masaüstü", JSON.stringify({ engine: await page.evaluate(() => window.satood.engine), t: st.t, mode: st.mode }));
    await ctx.close();
  }
  // 2) koyu tema + senaryo bağlantısı
  {
    const { ctx, page } = await open("senaryo", 1360, 900, "dark", "#tbatt");
    const st = await page.evaluate(() => window.satood.state());
    if (st.mode !== 2) problems.push(`senaryo: #tbatt bağlantısı SAFE'e sokmadı (mod ${st.mode})`);
    const tab = await page.locator('.tab[aria-selected="true"]').getAttribute("data-tab");
    if (tab !== "thermal") problems.push(`senaryo: sekme ${tab}`);
    console.log("senaryo", JSON.stringify(st));
    await ctx.close();
  }
  // 3) telefon genişliği: taşma yok, tablo açılıyor
  {
    const { ctx, page } = await open("telefon", 400, 800, "light");
    for (const tab of ["eps", "thermal", "payload", "adcs"]) {
      await page.click(`.tab[data-tab="${tab}"]`);
      await page.waitForTimeout(100);
      const o = await overflow(page);
      if (o > 0) problems.push(`telefon: ${tab} sekmesinde yatay taşma ${o}px`);
    }
    await page.click("#tele-details summary");
    await page.waitForTimeout(400);
    const filled = await page.evaluate(() => [...document.querySelectorAll("#tele-grid td.num")].filter((td) => td.textContent.trim() !== "").length);
    if (filled < 100) problems.push(`telefon: telemetri tablosu dolmadı (${filled} hücre)`);
    if ((await overflow(page)) > 0) problems.push("telefon: tablo açıkken yatay taşma");
    console.log("telefon", JSON.stringify({ filled }));
    await ctx.close();
  }
  await browser.close();
  if (problems.length) {
    console.log("SAYFA DENETİMİ BAŞARISIZ:\n  - " + problems.join("\n  - "));
    process.exit(1);
  }
  console.log("sayfa denetimi OK");
})().catch((e) => { console.error("SAYFA DENETİMİ ÇALIŞMADI:", e.message); process.exit(1); });
