#!/usr/bin/env python3
"""Tek dosyalık sayfa üretir: web/index.html + app.css + scene3d.js + app.js -> web/dist/page.html

Statik barındırma için web/ klasörü olduğu gibi yeter (index.html, app.css, app.js, dist/). Bu betik ise
stil ve betiği gövdeye gömülü, <html>/<head>/<body> etiketleri olmayan bir parça üretir: sayfayı kendi
iskeletine saran ortamlar (ör. Claude Artifact) için. Çekirdek dosyaları (satood.js, satood_asm.js) sayfanın
yanında, dokular assets/ altında yayımlanır; three.js sürümü sabitlenmiş olarak cdnjs'ten yüklenir.

Kullanım: python3 web/make_page.py   (önce: make web)
"""

from pathlib import Path

WEB = Path(__file__).resolve().parent
THREE_CDN = "https://cdnjs.cloudflare.com/ajax/libs/three.js/0.160.0/three.min.js"


def main() -> None:
    html = (WEB / "index.html").read_text(encoding="utf-8")
    body = html.split("<!-- body:start -->", 1)[1].split("<!-- body:end -->", 1)[0].strip()
    css = (WEB / "app.css").read_text(encoding="utf-8")
    js = (WEB / "scene3d.js").read_text(encoding="utf-8") + "\n" + (WEB / "app.js").read_text(encoding="utf-8")
    assert "</script" not in js.lower(), "betikler gövdeye gömülemez: </script içeriyor"
    page = "\n".join([
        "<title>SatOOD Canlı Simülatör</title>",
        '<meta name="claude:viewport-fit-sides" content="cover">',
        '<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=IBM+Plex+Mono:wght@400;500;600'
        '&family=IBM+Plex+Sans:wght@400;500;600&display=swap">',
        f"<style>\n{css}</style>",
        body,
        '<script>window.SATOOD_BASE = ""; window.SATOOD_ASSETS = "assets/";</script>',
        f'<script src="{THREE_CDN}"></script>',
        f"<script>\n{js}</script>",
        "",
    ])
    out = WEB / "dist" / "page.html"
    out.parent.mkdir(exist_ok=True)
    out.write_text(page, encoding="utf-8")
    # Yerel önizleme: parçayı en yalın iskeletle sarar (dist/ içinden açılır; çekirdek ve three.js yanında,
    # dokular bir üst klasörde).
    page = page.replace(THREE_CDN, "three.min.js").replace('SATOOD_ASSETS = "assets/"', 'SATOOD_ASSETS = "../assets/"')
    preview = (
        '<!doctype html><html lang="tr"><head><meta charset="utf-8">'
        '<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">'
        '<link rel="icon" href="data:,"></head><body>\n' + page + "</body></html>\n"
    )
    (WEB / "dist" / "page_preview.html").write_text(preview, encoding="utf-8")
    print(f"yazıldı: {out.relative_to(WEB.parent)} ({len(page) // 1024} KB) ve dist/page_preview.html")


if __name__ == "__main__":
    main()
