<div align="center">

# IEEE 802.11ax VoIP Scheduler (SRA) & CAC in NS-3

**Independent packet-level implementation of a custom `ns3::MultiUserScheduler` (`SraMultiUserScheduler`) and Call Admission Control (CAC) for Wi-Fi 6 OFDMA VoIP evaluation in `ns-3.40`**

<p>
  <a href="README.md"><b>🇬🇧 English</b></a> &nbsp;|&nbsp;
  <a href="README.fa.md">🇮🇷 فارسی (Persian)</a>
</p>

<p>
  <img src="https://img.shields.io/badge/NS--3-3.40-blue?style=flat-square" alt="NS-3 3.40">
  <img src="https://img.shields.io/badge/Wi--Fi%206-IEEE%20802.11ax-00A8E8?style=flat-square" alt="Wi-Fi 6 802.11ax">
  <img src="https://img.shields.io/badge/Language-C%2B%2B-00599C?style=flat-square&logo=cplusplus&logoColor=white" alt="C++">
  <img src="https://img.shields.io/badge/License-MIT-green?style=flat-square" alt="MIT License">
</p>

</div>

---

## Table of Contents

- [Overview](#overview)
- [Implemented Architecture](#implemented-architecture)
- [Debugging & ns-3.40 Platform Findings](#debugging--ns-340-platform-findings)
- [RU Allocation Mapping Table (20 MHz)](#ru-allocation-mapping-table-20-mhz)
- [Repository Structure](#repository-structure)
- [How to Build & Run](#how-to-build--run)
- [Simulation Results & Key Findings](#simulation-results--key-findings)
- [Limitations](#limitations)
- [References & Citation](#references--citation)
- [Author & License](#author--license)

---

## Overview

This project builds a from-scratch, **packet-level** implementation of the **SRA (Scheduling & Resource Allocation)** and **CAC (Call Admission Control)** algorithms proposed by **Estepa et al. (2024)** inside **`ns-3.40`**.

Unlike the authors' published Python code (which evaluates closed-form analytical equations from Appendix A without modeling PHY/MAC contention), this project subclasses **`ns3::MultiUserScheduler`** directly inside the NS-3 MAC layer and runs real UDP VoIP/BE traffic over the full IP stack, four-queue **EDCA** (`AC_VO`, `AC_VI`, `AC_BE`, `AC_BK`), random backoff, Block-Ack agreements, and **FlowMonitor**.

---

## Implemented Architecture

### 1. Candidate Selection & Descending Sort — Algorithm 1 (`src/sra-multi-user-scheduler.cc`)
- Inspects both EDCA `AC_VO` Traffic IDs (**TID 6 and TID 7**) in `TrySendingDlMuPpdu()`.
- Computes estimated TX duration per station using `WifiPhy::CalculateTxDuration()`.
- Sorts candidates in **descending order** (`O(N log N)`) so slower/larger packets are grouped together first, reducing OFDMA padding overhead.
- Selects up to **9 candidates** per 20 MHz HE MU PPDU.

### 2. Optimal RU Allocation Search — Algorithm 2 (`ChooseRuAllocation`)
- Scans all **12 standard IEEE 802.11ax 20 MHz RU allocation schemes** in constant time `O(1)`.
- Assigns wider RUs greedily to the heaviest (longest-duration) candidates first.
- Picks the scheme minimizing `T_MU-SDU` (tie-breaking on maximum `unusedRu` reserved for potential Best-Effort TXOP sharing).

### 3. Call Admission Control — Algorithm 3 (`src/voip-ax-scenario.cc`)
- Implemented as `CacAdmit()` prior to installing each new VoIP station's traffic generator.
- Estimates worst-case `T_VO / T_cycle` using a calibrated `300 µs` worst-case MU frame budget against threshold `α` (default `0.75`).
- Supports both **G.711** (`160 B` payload / `20 ms`, `~71.2 µs` PPDU at `HeMcs7`) and **G.729** (`20 B` payload / `20 ms`, `~57.6 µs` PPDU at `HeMcs7`) codecs mapped to `AC_VO` alongside a saturating `100 Mbps` Best-Effort UDP station.

### Baselines Supported
- **`sra`**: Custom `SraMultiUserScheduler`
- **`rr`**: NS-3 built-in `RrMultiUserScheduler` (**MU-RR**)
- **`su`**: Default single-user EDCA (**SU**)

---

## Debugging & ns-3.40 Platform Findings

Two major engineering challenges were diagnosed and documented during development (full details in [`docs/technical_report.pdf`](docs/technical_report.pdf)):

### 1. `AC_VO` QoS Queue Classification Bug
Early runs showed all VoIP packets landing on `TID 0` (`AC_BE`). After ruling out `Socket::SetIpTos()`, `Socket::SetPriority()`, and manual `SocketPriorityTag`, comparing against `examples/wireless/wifi-multi-tos.cc` revealed two root causes:
1. QoS ToS must be applied via **`InetSocketAddress::SetTos()`** *before* passing the address to `OnOffHelper`.
2. The correct ToS byte for **`AC_VO` is `0xC0`** (not `0xB8`, which maps to `AC_VI` video; `0x70` → `AC_BE`, `0x28` → `AC_BK`).

Once fixed, the full chain (`ToS → AC_VO → Block-Ack → Algorithm 1 & 2 RU selection`) was verified with live debug logs:
```text
Chosen RU allocation byte=192 unusedRu=0 T_MU-SDU=+314.4us
```

### 2. Confirmed `ns-3.40` DL-OFDMA PHY Limitation (`he-phy.cc:447`)
Immediately after the first successful RU allocation log, simulations aborted inside NS-3's PHY receive path:
```text
NS_ASSERT failed, cond="event->GetEndTime() == Simulator::Now()" file=he-phy.cc, line=447
```
- **Real bug fixed in our code ("Ghost User")**: When `TryAddMpdu()` rejected a candidate, its entry remained in `m_txParams.m_txVector`; we fixed this with `.erase(cand.staIt->aid)` and added a `count < 2` fallback to `SU_TX` (avoiding single-user `RU242` MU-MIMO misinterpretation).
- **Control experiment**: A `gdb` backtrace confirmed our scheduler was not on the crash call stack. Re-running the exact same scenario with NS-3's **built-in `RrMultiUserScheduler`** — even at a single fixed MCS (`HeMcs7`) — reproduced the **exact same `NS_ASSERT`**.
- **Conclusion**: Quantitative end-to-end sweeps were therefore collected using the stable **`SU` baseline** (one of the paper's three primary baselines), while **SRA logic correctness** was verified independently via debug logs. This aligns with recent literature (**Memoona & Kim, 2025**) noting that full OFDMA simulation in NS-3 requires dedicated PHY/MAC validation.

---

## RU Allocation Mapping Table (20 MHz)

The 12 standard IEEE 802.11ax 20 MHz RU patterns mapped 1-to-1 to NS-3's `ruAllocationByte` (`he-ru.cc`):

| Paper Row | `RU242` | `RU106` | `RU52` | `RU26` | Total RUs | NS-3 `ruAllocation` Byte |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| 1 | 0 | 0 | 0 | 9 | 9 | `0` |
| 2 | 0 | 0 | 1 | 7 | 8 | `1` |
| 3 | 0 | 0 | 2 | 5 | 7 | `3` |
| 4 | 0 | 0 | 3 | 3 | 6 | `7` |
| 5 | 0 | 0 | 4 | 1 | 5 | `15` |
| 6 | 0 | 1 | 2 | 0 | 3 | `16` |
| 7 | 0 | 1 | 0 | 5 | 6 | `32` |
| 8 | 0 | 1 | 1 | 3 | 5 | `40` |
| 9 | 0 | 1 | 2 | 1 | 4 | `56` |
| 10 | 0 | 2 | 0 | 0 | 2 | `96` |
| 11 | 0 | 0 | 4 | 0 | 4 | `112` |
| 12 | 1 | 0 | 0 | 0 | 1 | `192` |

---

## Repository Structure

```text
.
├── src/
│   ├── sra-multi-user-scheduler.h     # SraMultiUserScheduler class & RU allocation table
│   ├── sra-multi-user-scheduler.cc    # Algorithms 1 & 2, Ghost User fix, SU_TX guard
│   └── voip-ax-scenario.cc            # 802.11ax VoIP + BE scenario, CAC, FlowMonitor
├── results/
│   ├── results_su.csv                 # Conservative SU sweep (N = 2..28, G.711 & G.729)
│   └── results_su_dense.csv           # Dense SU saturation sweep (N = 1..50)
├── docs/
│   ├── images/
│   │   └── scheduler_comparison.webp  # Analytical ref. vs. NS-3 packet-level SU results
│   └── technical_report.pdf           # Full 42-page technical report (Persian)
├── .gitignore
├── LICENSE                            # MIT License
├── README.md                          # English documentation
└── README.fa.md                       # Persian documentation
```

---

## How to Build & Run

1. Copy the source files into a subdirectory inside `ns-3.40/scratch/`:
   ```bash
   mkdir -p ~/ns-3.40/scratch/voip-ax
   cp src/sra-multi-user-scheduler.h ~/ns-3.40/scratch/voip-ax/
   cp src/sra-multi-user-scheduler.cc ~/ns-3.40/scratch/voip-ax/
   cp src/voip-ax-scenario.cc ~/ns-3.40/scratch/voip-ax/
   ```

2. Run from your `ns-3.40` root directory:
   ```bash
   # Stable SU baseline (used for full quantitative sweeps)
   ./ns3 run "voip-ax-scenario --nVoip=20 --scheduler=su --codec=g711 --alpha=0.75"

   # Inspect SRA Algorithm 1 & 2 RU allocation decisions
   NS_LOG="SraMultiUserScheduler=debug" ./ns3 run "voip-ax-scenario --nVoip=9 --scheduler=sra --codec=g711"

   # Built-in MU-RR baseline (control test for ns-3.40 he-phy.cc:447)
   ./ns3 run "voip-ax-scenario --nVoip=3 --scheduler=rr --codec=g711"
   ```

### Supported CLI Arguments

| Flag | Default | Description |
| :--- | :---: | :--- |
| `--nVoip` | `10` | Number of VoIP stations (before CAC) |
| `--codec` | `g711` | VoIP codec (`g711` or `g729`) |
| `--scheduler` | `sra` | Scheduler mode (`sra` \| `rr` \| `su`) |
| `--alpha` | `0.75` | CAC air-time threshold ratio |
| `--enableCac` | `true` | Enable or disable CAC admission check |

---

## Simulation Results & Key Findings

<p align="center">
  <img src="docs/images/scheduler_comparison.webp" alt="IEEE 802.11ax VoIP Scheduler Comparison" width="900">
  <br>
  <em>Published analytical baselines (MU-VO/MU-RR/SU) overlaid with our NS-3 packet-level SU results (lines truncated at saturation).</em>
</p>

### SU Packet-Level Sweep (`N = 2–28`, Conservative Run — [`results/results_su.csv`](results/results_su.csv))
- **Delay growth**: Increases nearly linearly from **`0.666 ms`** (`N=2`) to **`14.666 ms`** (`N=28`) for G.711 (nearly identical for G.729: `0.670 ms` → `14.630 ms`).
- **Air-time starvation**: Best-Effort throughput stays flat at **`~102.7 Mbps`** up to `N=20`, then drops **`~17%`** to **`85.6 Mbps`** at `N=28`.

### Dense Saturation Sweep (`N = 1–50` — [`results/results_su_dense.csv`](results/results_su_dense.csv))
Reveals **three classic CSMA/CA operating regimes**:
1. **Stable linear regime (`N ≈ 1–30`)**: Delay climbs smoothly from `~0.4 ms` to `~18 ms`; BE throughput holds near `102.7 Mbps` until `N ≈ 23`, then falls linearly past `50%` at `N=33`.
2. **Saturation knee (`N ≈ 34–37`)**: Delay jumps sharply (~8×) from `~18 ms` to **`>140 ms`** for G.711 (`~134 ms` for G.729) at `N=37`.
3. **Over-saturation instability (`N > 37`)**: Heavy contention and exponential backoff cause severe oscillations (G.711 delay `48–219 ms`; G.729 peaks near **`385 ms`** at `N=50`).

### Cross-Validation with Reference Paper
Our NS-3 SU packet-level delay matches the analytical SU baseline's order of magnitude and growth trend (~`1.5×` higher due to real contention, random backoff, and per-packet dynamics not captured by closed-form averages).

---

## Limitations

- Full end-to-end **DL-OFDMA** quantitative comparison of `SRA` vs. `MU-RR` is blocked by the confirmed `ns-3.40` `he-phy.cc:447` assertion.
- `ComputeUlMuInfo()` (uplink Trigger Frame scheduling) and Multi-TID `VO + BE` TXOP sharing within a single HE MU PPDU are left as future work.
- The simplified `VO Air-Time Ratio` metric in the report measures PPDU airtime only (lower bound excluding `ACK`/`SIFS`/`DIFS`/backoff overhead).
- Fixed MCS (`HeMcs7`), CBR traffic (no VAD), symmetric UL/DL traffic, and no legacy/hidden-node interference were assumed to isolate scheduler behavior.

---

## References & Citation

1. **R. Estepa, M. Davis, V. Mayor, and A. Estepa**, *"Supporting VoIP communication in IEEE 802.11ax networks: A new admission control and scheduling resource allocation scheme,"* **Computer Communications**, vol. 224, pp. 225–241, 2024. DOI: [`10.1016/j.comcom.2024.06`](https://doi.org/10.1016/j.comcom.2024.06)
2. **Memoona and S. W. Kim**, *"Performance and simulation analysis of 802.11ax OFDMA in contention-driven scenarios,"* **PeerJ Computer Science**, vol. 11, p. e2687, 2025. DOI: [`10.7717/peerj-cs.2687`](https://doi.org/10.7717/peerj-cs.2687)

```bibtex
@article{estepa2024supporting,
  author  = {Estepa, R. and Davis, M. and Mayor, V. and Estepa, A.},
  title   = {Supporting {VoIP} communication in {IEEE 802.11ax} networks: A new admission control and scheduling resource allocation scheme},
  journal = {Computer Communications},
  volume  = {224},
  pages   = {225--241},
  year    = {2024},
  doi     = {10.1016/j.comcom.2024.06}
}
```

---

## Author & License

- **Author:** Nima Nazemi — *Multimedia Networking Course, Summer 2026 (1405)*
- **Technical Report:** [`docs/technical_report.pdf`](docs/technical_report.pdf) (42 pages, Persian)
- **License:** Distributed under the [MIT License](LICENSE).
