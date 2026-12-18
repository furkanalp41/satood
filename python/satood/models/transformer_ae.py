"""Transformer otokodlayıcı (T43, ML-05). Eğitim / skor / kayıt `AutoencoderDetector`'da (autoencoder.py).

Belirteç (token) = bir saniye: 50 kanallık satır doğrusal katmanla `d` boyuta taşınır, sabit sinüs konum kodu eklenir
ve zaman ekseninde öz-dikkat (self-attention) katmanlarından geçer. Öz-dikkat her adımın girdisini çıktıya doğrudan
taşıyabildiği için kısıtsız bir Transformer "otokodlayıcı" özdeşliği öğrenir: arızalı pencereyi de kusursuz kurar ve
skor bilgi taşımaz. İki varyant bu kısa yolu iki ayrı biçimde kapatır (karar: Furkan, 2026-12-11):

    bottleneck (varsayılan, ana tablo)
        x [B, L, C] → enkoder → zaman ortalaması → doğrusal darboğaz z [B, Z]
                    → z her konuma kopyalanır + konum kodu → dekoder → x̂ [B, L, C]
        Pencerenin bütün bilgisi Z sayıdan geçer; LSTM-AE (T42) ile aynı Z = 32. İki model yalnız darboğaz
        genişliğinde eşittir: parametre sayısı (2,4×) ve hesap maliyeti (~10×) eşit değildir (AUTOENCODERS.md).

    masked (ablasyon, E6)
        Son m adım (m = `score_last`) girdide öğrenilen bir maske belirteciyle değiştirilir; ağ onları önceki L − m
        adımdan tahmin eder. Darboğaz yok; kısa yol, tahmin edilen adımların girdide hiç bulunmamasıyla kapanır.
        Kayıp ve skor yalnız o m adımdadır (`loss_last`).

Dikkat nedensel maske kullanmaz: pencere sonu-hizalıdır (EVALUATION_PROTOCOL §1), içindeki bütün adımlar geçmiştir.
"""

from __future__ import annotations

import math

import torch
from torch import nn

from satood.models.autoencoder import AEConfig, AutoencoderDetector

VARIANTS = ("bottleneck", "masked")
DEFAULT_MODEL = {"variant": "bottleneck", "d_model": 64, "heads": 4, "layers": 2, "ff": 128, "latent": 32,
                 "dropout": 0.1}


def positional_encoding(length: int, d_model: int) -> torch.Tensor:
    """Sabit sinüs konum kodu [L, d] (Vaswani vd. 2017): öğrenilen parametre yok, pencere uzunluğuna göre üretilir."""
    pos = torch.arange(length, dtype=torch.float32).unsqueeze(1)
    freq = torch.exp(torch.arange(0, d_model, 2, dtype=torch.float32) * (-math.log(10000.0) / d_model))
    pe = torch.zeros(length, d_model)
    pe[:, 0::2] = torch.sin(pos * freq)
    pe[:, 1::2] = torch.cos(pos * freq)[:, : d_model // 2]
    return pe


def _stack(d_model: int, heads: int, ff: int, layers: int, dropout: float) -> nn.Module:
    # Ön-normlu (pre-norm) bloklar: ısınma (warm-up) takvimi olmadan sabit öğrenme oranıyla kararlı eğitilir.
    layer = nn.TransformerEncoderLayer(d_model, heads, ff, dropout, activation="gelu", batch_first=True,
                                       norm_first=True)
    return nn.TransformerEncoder(layer, layers, norm=nn.LayerNorm(d_model), enable_nested_tensor=False)


class _BottleneckNet(nn.Module):
    def __init__(self, n_channels: int, window: int, m: dict):
        super().__init__()
        d = m["d_model"]
        self.embed = nn.Linear(n_channels, d)
        self.encoder = _stack(d, m["heads"], m["ff"], m["layers"], m["dropout"])
        self.to_latent = nn.Linear(d, m["latent"])
        self.from_latent = nn.Linear(m["latent"], d)
        self.decoder = _stack(d, m["heads"], m["ff"], m["layers"], m["dropout"])
        self.out = nn.Linear(d, n_channels)
        self.register_buffer("pos", positional_encoding(window, d), persistent=False)

    def encode(self, x: torch.Tensor) -> torch.Tensor:
        h = self.encoder(self.embed(x) + self.pos)
        return self.to_latent(h.mean(dim=1))               # [B, Z]

    def decode(self, z: torch.Tensor) -> torch.Tensor:
        # Bütün konumlar aynı z'yi alır; onları birbirinden ayıran yalnız konum kodudur.
        q = self.from_latent(z).unsqueeze(1) + self.pos    # [B, L, d]
        return self.out(self.decoder(q))                   # [B, L, C]

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        return self.decode(self.encode(x))


class _MaskedNet(nn.Module):
    def __init__(self, n_channels: int, window: int, m: dict, masked_steps: int):
        super().__init__()
        if not 0 < masked_steps < window:
            raise ValueError(f"maskelenen adım sayısı (score_last = {masked_steps}) pencereden ({window}) kısa olmalı")
        d = m["d_model"]
        self.masked_steps = masked_steps
        self.embed = nn.Linear(n_channels, d)
        self.mask_token = nn.Parameter(torch.zeros(d))
        self.encoder = _stack(d, m["heads"], m["ff"], m["layers"], m["dropout"])
        self.out = nn.Linear(d, n_channels)
        self.register_buffer("pos", positional_encoding(window, d), persistent=False)

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        h = self.embed(x)
        keep = h[:, : -self.masked_steps, :]
        hidden = self.mask_token.expand(h.shape[0], self.masked_steps, -1)
        return self.out(self.encoder(torch.cat([keep, hidden], dim=1) + self.pos))


class TransformerAutoencoder(AutoencoderDetector):
    name = "transformer_ae"

    def __init__(self, config: AEConfig | None = None, **overrides):
        model = overrides.pop("model", {})
        super().__init__(config, **overrides)
        # Öncelik: varsayılanlar < yapılandırmanın kendi model ayarları (ör. kayıttan) < açık verilenler.
        m = {**DEFAULT_MODEL, **self.config.model, **model}
        unknown = sorted(set(m) - set(DEFAULT_MODEL))
        if unknown:
            raise TypeError(f"bilinmeyen model ayarı: {unknown}")
        if m["variant"] not in VARIANTS:
            raise ValueError(f"variant {VARIANTS} içinden olmalı: {m['variant']!r}")
        if m["d_model"] % m["heads"] != 0:
            raise ValueError(f"d_model ({m['d_model']}) dikkat başı sayısına ({m['heads']}) bölünmeli")
        self.config.model = m

    def build(self, n_channels: int, window: int) -> nn.Module:
        m = self.config.model
        if m["variant"] == "masked":
            return _MaskedNet(n_channels, window, m, self.config.score_last)
        return _BottleneckNet(n_channels, window, m)

    def loss_last(self) -> int | None:
        return self.config.score_last if self.config.model["variant"] == "masked" else None
