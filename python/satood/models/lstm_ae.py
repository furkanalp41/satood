"""LSTM enkoder–dekoder otokodlayıcı (T42, ML-05; Malhotra vd. 2016, EncDec-AD).

    x [B, L, C] → enkoder LSTM (C → H) → son gizli durum → doğrusal darboğaz z (Z)
                → z her adıma tekrarlanır → dekoder LSTM (Z → H) → doğrusal (H → C) → x̂ [B, L, C]

Darboğaz pencerenin bütününü tek bir vektöre sıkıştırır; ağ nominal dinamiği ancak onu "anlayarak" yeniden
kurabilir. Malhotra vd. dekoderi ters sırada ve kendi çıktısıyla besler; burada z'yi her adıma veren daha basit ve
paralel "tekrarlanan gizil" dekoder kullanılıyor (aynı aile, eğitimi daha kararlı). Eğitim/skor/kayıt
`AutoencoderDetector`'da (autoencoder.py).
"""

from __future__ import annotations

import torch
from torch import nn

from satood.models.autoencoder import AEConfig, AutoencoderDetector

DEFAULT_MODEL = {"hidden": 64, "latent": 32, "layers": 1}


class _LSTMAENet(nn.Module):
    def __init__(self, n_channels: int, hidden: int, latent: int, layers: int):
        super().__init__()
        self.encoder = nn.LSTM(n_channels, hidden, num_layers=layers, batch_first=True)
        self.to_latent = nn.Linear(hidden, latent)
        self.decoder = nn.LSTM(latent, hidden, num_layers=layers, batch_first=True)
        self.out = nn.Linear(hidden, n_channels)

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        _, (h, _) = self.encoder(x)
        z = self.to_latent(h[-1])                          # [B, Z]
        rep = z.unsqueeze(1).expand(-1, x.shape[1], -1)    # [B, L, Z]
        y, _ = self.decoder(rep)
        return self.out(y)                                 # [B, L, C]


class LSTMAutoencoder(AutoencoderDetector):
    name = "lstm_ae"

    def __init__(self, config: AEConfig | None = None, **overrides):
        model = overrides.pop("model", {})
        super().__init__(config, **overrides)
        # Precedence: defaults < the config's own model settings (e.g. from a checkpoint) < explicit overrides.
        self.config.model = {**DEFAULT_MODEL, **self.config.model, **model}

    def build(self, n_channels: int, window: int) -> nn.Module:  # noqa: ARG002 - pencere uzunluğundan bağımsız
        m = self.config.model
        return _LSTMAENet(n_channels, m["hidden"], m["latent"], m["layers"])
