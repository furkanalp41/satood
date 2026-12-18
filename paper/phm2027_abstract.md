# PHM Society 2027 — abstract (T64)

**Conference:** PHM 2027, 19th Annual Conference of the Prognostics and Health Management Society,
27–29 Sep 2027, Long Beach, CA · **Abstract deadline (extended):** 20 Dec 2026 · **Notification (extended):**
15 Jan 2027 · **Full paper:** 18 Apr 2027 (ADR-008)

**Submission (decided 2026-12-14):** we submit the abstract; Büşra submits it before 20 Dec 2026. Needed first:
Furkan's author line below (department, institution, e-mail).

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

> **Revision note (2026-10-28):** this paragraph was rewritten by Claude Code after Furkan's #63 review
> (official PHM rules: single paragraph, at least 300 words, no abbreviations, footnotes, references or
> equations; wording fixes for sensor-fault magnitudes, fault propagation and "to our knowledge"). Büşra had
> approved the earlier 265-word, four-paragraph version; **she approved this version on 2026-10-28, including the three choices below.** Content
> and claims are unchanged; no new result or finding was added. Choices (approved): the benchmark name SatOOD
> is left out of the body because it abbreviates "satellite out-of-distribution" (re-add it if the name is
> treated as a proper noun); "composite F1" is written "composite F-score"; "50 channels at 1 Hz" is
> written "fifty telemetry channels sampled once per second".

Data-driven fault detection for spacecraft is usually evaluated on telemetry with few expert-labelled anomalies
and on fixed, in-distribution splits. Under such splits, supervised detectors have been reported to outperform
unsupervised ones, yet in operation a detector meets fault types that were never labelled. Whether detectors
trained only on nominal telemetry generalize better than supervised classifiers to fault families unseen during
training, once fault difficulty is controlled, remains, to our knowledge, an open question. We present an open
benchmark for out-of-distribution fault detection, designed to address this question, built on Trick, the
simulation environment of the National Aeronautics and Space Administration. A physics-based model of a
CubeSat-class Earth-observation satellite couples orbit and environment, attitude determination and control,
electrical power, a ten-node thermal network, and payload with communications, and produces fifty telemetry
channels sampled once per second. A deterministic injector adds twelve parametric fault families, six at the
sensor level and six at the component level; additive sensor-fault magnitudes are expressed in multiples of each
channel's nominal variability. Faults are injected upstream of the flight software so that they can propagate
through the closed control loop and the subsystem couplings instead of appearing only in the corrupted channel.
Unsupervised detectors, namely limit checking, Isolation Forest, a one-class support vector machine, and long
short-term memory and Transformer autoencoders, are trained on nominal runs only; supervised classifiers, namely
a one-dimensional convolutional neural network, a long short-term memory network and gradient-boosted trees, also
see faults from the training families. Evaluation follows leave-one-family-out, severity-extrapolation,
target-transfer and operational-shift protocols and scores an event-aware composite F-score at a fixed
false-alarm rate. A generalization gap, contrasted between the two detector classes, separates the intrinsic
difficulty of a fault family from the cost of not having seen it. We will quantify this relative robustness per
fault family and release the simulator, the labelled dataset and the evaluation code so that the comparison can
be reproduced and extended by other researchers.

**Word count:** 320 (abstract paragraph only; whitespace-separated tokens, hyphenated compounds count as one;
counted with a script: `text.split()`). One paragraph; no abbreviations, footnotes, references or equations.
Official minimum: 300 words (see "CFP check" below).

## Keywords

satellite telemetry; fault detection; out-of-distribution generalization; fault injection; anomaly detection
benchmark; spacecraft simulation

## Consistency check against the project documents

| Claim in the abstract | Source |
|---|---|
| Trick, the National Aeronautics and Space Administration simulation environment | ARCHITECTURE §4, SIM-01 |
| Coupled orbit/environment, ADCS, EPS, 10-node thermal, payload + communications | ARCHITECTURE §4.3–§4.4, ADR-009, T11–T17 |
| Fifty telemetry channels sampled once per second | `configs/channels.yaml` v1 (50 channels, `rate_hz: 1.0`) |
| 12 families, 6 sensor + 6 component | `configs/faults.yaml`, FAULT_MODEL §1 |
| Additive sensor-fault magnitudes in multiples of each channel's nominal variability | FAULT_MODEL (σ units), ADR-005 `sigma_ref` (a nominal-variability measure, not the noise; `stuck` and `scale` are not in σ units, hence "additive") |
| Faults injected upstream of the flight software so that they *can* propagate | ARCHITECTURE §4.2: component faults P20, sensor faults P50, FSW P60 (T20 merged). The abstract still claims only that faults *can* propagate; measured signatures are in FAULT_SIGNATURES (T21a/T21b), not in the abstract |
| Unsupervised: limit checking, Isolation Forest, one-class support vector machine, long short-term memory and Transformer autoencoders | T41, T42, T43 |
| Supervised: one-dimensional convolutional neural network, long short-term memory network, gradient-boosted trees | T44 |
| LOFO, severity extrapolation, target transfer, operational shift | FAULT_MODEL §3: E2, E3, E4, E5 |
| Event-aware composite F-score at a fixed false-alarm rate | EVALUATION_PROTOCOL (Garg et al. composite F1; FAR 1/24 h) |
| Generalization gap separating difficulty from not-seen | FAULT_MODEL §3 (Gap, RelRob) |
| No results claimed | "We will quantify" only (T64 rule) |
| "Has been reported" (not "is established") for supervised > unsupervised | #48 review suggestion 1 |
| "Remains, to our knowledge, an open question" (not "remains open") | #63 review; targeted literature search done 2026-11-10 (RELATED_WORK.md §(iii)): closest precedent Neupane et al. 2024 (vibration, supervised classifier degrades on unseen fault types) does not use spacecraft telemetry or control fault difficulty, so the qualified claim stands |

No citations in the abstract. The #48 correction for Garg (metrics fail to penalize trivial detectors, not
"threshold choices inflate scores") applies to the paper's gap paragraph (T61); the abstract does not repeat
that sentence.

## CFP check (accessed 2026-12-14)

- [Key dates](https://phm2027.phmsociety.org/key-dates/): abstract submissions (extended) **Sunday, 20 Dec 2026**;
  abstract acceptance notification (extended) 15 Jan 2027; full paper 18 Apr 2027; final papers 15 Aug 2027.
- [Submission instructions](https://phm2027.phmsociety.org/submission-instructions/): the abstract must

  > "Consist of a single paragraph with a minimum of 300 words … Be self-contained; without abbreviations,
  > footnotes, references, or mathematical equations."

  The abstract above follows this: one paragraph, 320 words, every abbreviation written out, no footnotes,
  references or equations. The same page's FAQ says abstract submission is optional but highly encouraged, and an
  abstract is not a prerequisite for a full paper.
- [Submission guidelines](https://papers.phmsociety.org/index.php/phmconf/about/submissions): checklist (not
  previously published / under review elsewhere; PDF, Word, RTF or OpenOffice; author guidelines; permission
  and no ITAR / proprietary content).
- Earlier checks (2026-10-27) used the 2026 site (`phm2026.phmsociety.org/phm2027/`, now 404) with the old dates
  29 Nov / 13 Dec 2026; replaced by the PHM 2027 site above.
- The earlier "300 words at most" from T64 was only a fallback ("or the CFP limit"); the official minimum of 300 words
  applies.
