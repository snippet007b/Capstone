# 8-Bit Discrete SAR ADC for Photovoltaic MPPT Monitoring

Bare-metal C++ firmware, experimental ramp characterization datasets, and Python static linearity analysis tools for an **8-bit charge-redistribution Successive Approximation Register (SAR) Analog-to-Digital Converter (ADC)** realized on a custom PCB.

Developed as part of a Fall 2026 Electrical Engineering Capstone project (Texas A&M University), this ADC sequentially samples the **input voltage**, **input current**, and **output voltage** of a photovoltaic (PV) Maximum Power Point Tracking (MPPT) system using a **Banana Pi M3** (`Allwinner A83T` SoC) via memory-mapped GPIO.

---

## Repository Structure & Navigation

```text
Capstone/
├── controller/                  # Bare-metal C++ SAR controller firmware for Banana Pi M3
│   ├── main.cpp                 # Main acquisition loop, channel sequencing, & CSV data logger
│   └── sar_controller.h         # Memory-mapped Allwinner A83T GPIO & 8-bit binary search driver
│
├── dataset/                     # Raw experimental measurement data
│   └── hardware_adc_data.csv    # 100,000-sample linear ramp capture (Timestamp_us, Conversion_Num, Channel, Code)
│
└── supplementary/               # Hardware verification scripts, linearity analysis, & processed tables
    ├── pin_check.c              # GPIO & 40-pin header continuity verification utility
    ├── sar_adc_analysis.py      # Endpoint-corrected histogram DNL/INL analysis & plotting scripts
    ├── sar_data.py              # Data verification script
    ├── dnl_inl_results.csv      # Summary DNL/INL metrics workbook
    └── dnl_inl_full_stats.csv   # Complete per-code (0–255) hit counts, DNL (LSB), and INL (LSB) table# Capstone
All files related to the ML-based MPPT system
