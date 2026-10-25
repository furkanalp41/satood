# PHM Society 2027 — abstract (T64)

**Conference:** PHM 2027, 19th Annual Conference of the Prognostics and Health Management Society,
27–29 Sep 2027, Long Beach, CA · **Abstract deadline:** 29 Nov 2026 · **Notification:** 13 Dec 2026 ·
**Full paper:** 18 Apr 2027 (ADR-008)

**Track:** Technical Research Papers
**Topics:** Space Technologies and Systems; Data-Driven Approaches; Detection, Diagnostics, and Prognostics
Methods; Standards, Metrics, and Verification & Validation

## Title

Do Unsupervised Detectors Generalize Better to Unseen Faults? A Simulation Benchmark for
Out-of-Distribution Fault Detection in Satellite Telemetry

## Authors

- Furkan Alp Günay — TODO department, institution, e-mail
- Büşra Mangaoğlu — Department of Computer Engineering, Süleyman Demirel University, Isparta, Türkiye — l2221032008@ogr.sdu.edu.tr

## Abstract

Data-driven fault detection for spacecraft is usually evaluated on telemetry with few expert-labelled
anomalies and on fixed, in-distribution splits. Under such splits, supervised detectors have been reported to
outperform unsupervised ones, yet in operation a detector meets fault types that were never labelled. Whether
detectors trained only on nominal telemetry generalize better than supervised classifiers to fault families
unseen during training, once fault difficulty is controlled, remains open.

We present SatOOD, an open benchmark built on NASA's Trick simulation environment. A physics-based model of a
CubeSat-class Earth-observation satellite couples orbit and environment, attitude determination and control,
electrical power, a ten-node thermal network, and payload with communications, and produces 50 telemetry
channels at 1 Hz. A deterministic injector adds twelve parametric fault families, six at the sensor level and
six at the component level; sensor fault severity is normalized to each channel's nominal noise. Faults
propagate through the closed control loop and the subsystem couplings instead of appearing only in the
corrupted channel.

Unsupervised detectors (limit checking, Isolation Forest, one-class SVM, LSTM and Transformer autoencoders)
are trained on nominal runs only; supervised classifiers (1D-CNN, LSTM, gradient-boosted trees) also see
faults from the training families. Evaluation follows leave-one-family-out, severity-extrapolation,
target-transfer and operational-shift protocols and scores event-aware composite F1 at a fixed false-alarm
rate. A generalization gap, contrasted between the two detector classes, separates the intrinsic difficulty
of a fault family from the cost of not having seen it.

We will quantify this relative robustness per fault family and release the simulator, the labelled dataset
and the evaluation code so that the comparison can be reproduced and extended.

**Word count:** 265 (abstract body; limit used: 300, see "CFP check" below)

## Keywords

satellite telemetry; fault detection; out-of-distribution generalization; fault injection; anomaly detection
benchmark; spacecraft simulation

## Consistency check against the project documents

| Claim in the abstract | Source |
|---|---|
| NASA Trick simulator | ARCHITECTURE §4, SIM-01 |
| Coupled orbit/environment, ADCS, EPS, 10-node thermal, payload + communications | ARCHITECTURE §4.3–§4.4, ADR-009, T11–T17 |
| 50 telemetry channels at 1 Hz | `configs/channels.yaml` v1 (50 channels, `rate_hz: 1.0`) |
| 12 families, 6 sensor + 6 component | `configs/faults.yaml`, FAULT_MODEL §1 |
| Sensor severity normalized to nominal noise | FAULT_MODEL (σ units), ADR-005 `sigma_ref` |
| Unsupervised: limit, IF, OC-SVM, LSTM-AE, Transformer-AE | T41, T42, T43 |
| Supervised: 1D-CNN, LSTM, GBDT | T44 |
| LOFO, severity extrapolation, target transfer, operational shift | FAULT_MODEL §3: E2, E3, E4, E5 |
| Composite F1 at fixed FAR | EVALUATION_PROTOCOL (Garg et al. composite F1; FAR 1/24 h) |
| Generalization gap separating difficulty from not-seen | FAULT_MODEL §3 (Gap, RelRob) |
| No results claimed | "We will quantify" only (T64 rule) |
| "Has been reported" (not "is established") for supervised > unsupervised | #48 review suggestion 1 |

No citations in the abstract. The #48 correction for Garg (metrics fail to penalize trivial detectors, not
"threshold choices inflate scores") applies to the paper's gap paragraph (T61); the abstract does not repeat
that sentence.

## CFP check (accessed 2026-10-26)

- [PHM 2027 announcement](https://phm2026.phmsociety.org/phm2027/): abstract 29 Nov 2026, notification 13 Dec
  2026, full paper 18 Apr 2027; two tracks (Technical Research Papers, Industry Experience Papers); 33 topics
  of interest. **No abstract length or format is stated.**
- [Submission guidelines](https://papers.phmsociety.org/index.php/phmconf/about/submissions): checklist (not
  previously published / under review elsewhere; PDF, Word, RTF or OpenOffice; author guidelines; permission
  and no ITAR / proprietary content). No abstract-specific fields or limit stated; the portal form may ask for
  more after login.
- Therefore: 300 words is our safe limit (T64 rule); to be re-checked when the portal opens the PHM 2027
  abstract form.
