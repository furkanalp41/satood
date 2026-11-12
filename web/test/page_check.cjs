// Sayfanın başsız tarayıcıda davranış denetimi (isteğe bağlı; playwright-core ve Chrome gerekir):
//   PLAYWRIGHT_CORE=/yol/playwright-core CHROME=/opt/google/chrome/chrome node web/test/page_check.cjs http://127.0.0.1:8791/index.html
// Denetlenenler: konsol hatası yok; masaüstü ve telefon genişliğinde yatay taşma yok; simülasyon ilerliyor;
// arıza formu ve senaryo bağlantısı uyduyu SAFE'e sokuyor; grafik üzerinde ipucu açılıyor; telemetri tablosu doluyor.
const { chromium } = require(process.env.PLAYWRIGHT_CORE || "playwright-core");
const url = process.argv[2] || "http://127.0.0.1:8791/index.html";

(async () => {
  const browser = await chromium.launch({
    executablePath: process.env.CHROME || undefined,
    headless: true,
    args: ["--no-sandbox", "--disable-gpu"],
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
