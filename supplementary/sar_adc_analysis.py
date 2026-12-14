import os
import numpy as np
import pandas as pd
import matplotlib.pyplot as plt

# ==============================================================================
# Configuration
# ==============================================================================
CSV_FILE        = "hardware_adc_data.csv"
TARGET_CHANNEL  = 0
N_BITS          = 8
VREF            = 1.000   # Volts
VCM             = 1.250   # Volts
ACTIVE_MAX_CODE = 248     # Upper bound for active-window (non-compressed) stats
OUT_DIR         = "sar_adc_plots"
OUT_CSV         = "dnl_inl_full_stats.csv"

# ==============================================================================
# 1. Load & Validate Data
# ==============================================================================
if not os.path.exists(CSV_FILE):
    raise FileNotFoundError(f"Could not find '{CSV_FILE}' in {os.getcwd()}")

os.makedirs(OUT_DIR, exist_ok=True)

df_raw = pd.read_csv(CSV_FILE)
df = df_raw[df_raw["Channel"] == TARGET_CHANNEL].copy().reset_index(drop=True)

n_codes   = 2 ** N_BITS
max_code  = n_codes - 1
lsb_mv    = (VREF / n_codes) * 1e3
codes     = df["Code"].to_numpy(dtype=int)
ts_us     = df["Timestamp_us"].to_numpy(dtype=float)

# ==============================================================================
# 2. Timing & Sampling Rate Analysis
# ==============================================================================
dt_us          = np.diff(ts_us)
total_dur_s    = (ts_us[-1] - ts_us[0]) * 1e-6
mean_dt_us     = np.mean(dt_us)
median_dt_us   = np.median(dt_us)
std_dt_us      = np.std(dt_us)
sample_rate_hz = 1e6 / mean_dt_us

# ==============================================================================
# 3. Histogram, DNL, and INL Computation (Endpoint-Corrected Ramp Method)
# ==============================================================================
hist = np.bincount(codes, minlength=n_codes)

# Interior codes: 1 through 254 (excluding endpoint bins 0 and 255)
interior_codes = np.arange(1, max_code)
interior_hits  = hist[1:max_code]
total_interior = np.sum(interior_hits)
ideal_hits_bin = total_interior / (n_codes - 2)

# DNL[k] = (H[k] / H_ideal) - 1  for interior codes 1..254
dnl = np.full(n_codes, np.nan)
dnl[1:max_code] = (interior_hits / ideal_hits_bin) - 1.0

# Endpoint-corrected INL[k] = cumulative sum of DNL[1..k]
inl = np.full(n_codes, np.nan)
inl[0] = 0.0
inl[1:max_code] = np.cumsum(dnl[1:max_code])
inl[max_code] = inl[max_code - 1]

# Active-window DNL/INL (codes 1..ACTIVE_MAX_CODE, excluding upper saturation)
active_slice   = slice(1, ACTIVE_MAX_CODE + 1)
active_ideal   = np.mean(hist[active_slice])
dnl_active     = (hist[active_slice] / active_ideal) - 1.0
inl_active     = np.cumsum(dnl_active)

# Missing interior codes & monotonicity
missing_codes = [int(c) for c in interior_codes if hist[c] == 0]
coverage_pct  = (1.0 - len(missing_codes) / len(interior_codes)) * 100.0
is_monotonic  = bool(np.all(dnl[1:max_code] > -1.0))

# Major-carry transition errors (bit transitions: 011..1 -> 100..0)
major_carries = {
    "MSB (127 -> 128)":         128,
    "Bit 6 (63 -> 64)":          64,
    "Bit 5 (31 -> 32)":          32,
    "Bit 4 (15 -> 16)":          16,
    "Bit 3 (7 -> 8)":             8,
    "Upper Carry (191 -> 192)": 192,
}

# Effective Resolution & ENOB estimates from static linearity
peak_dnl       = np.nanmax(np.abs(dnl))
peak_inl       = np.nanmax(np.abs(inl))
rms_dnl        = np.sqrt(np.nanmean(dnl[1:max_code] ** 2))
rms_inl        = np.sqrt(np.nanmean(inl[1:max_code] ** 2))
active_pk_dnl  = np.max(np.abs(dnl_active))
active_pk_inl  = np.max(np.abs(inl_active))
active_rms_dnl = np.sqrt(np.mean(dnl_active ** 2))
active_rms_inl = np.sqrt(np.mean(inl_active ** 2))

# Static ENOB loss from INL: ENOB_static = N - log2(Peak_INL + 1)
enob_full   = max(0.0, N_BITS - np.log2(peak_inl + 1.0))
enob_active = max(0.0, N_BITS - np.log2(active_pk_inl + 1.0))

# Save detailed per-code table
results_df = pd.DataFrame({
    "Code":            np.arange(n_codes),
    "Binary":          [f"{c:08b}" for c in range(n_codes)],
    "Ideal_Voltage_V": np.arange(n_codes) * (VREF / n_codes),
    "Hits":            hist,
    "DNL_LSB":         dnl,
    "INL_LSB":         inl,
})
results_df.to_csv(OUT_CSV, index=False)

# ==============================================================================
# 4. Print Comprehensive Statistical Report
# ==============================================================================
sep = "=" * 72
print(sep)
print(f"  8-BIT SAR ADC HARDWARE CHARACTERIZATION REPORT ({CSV_FILE})")
print(sep)
print(f"  Resolution / Reference : {N_BITS}-bit | VREF = {VREF:.3f} V | VCM = {VCM:.3f} V | 1 LSB = {lsb_mv:.3f} mV")
print(f"  Total Samples (Ch {TARGET_CHANNEL})   : {len(codes):,}")
print(f"  Capture Duration       : {total_dur_s:.3f} s  (Effective Rate: {sample_rate_hz:,.1f} S/s)")
print(f"  Conversion Period (dt) : Mean = {mean_dt_us:.2f} us | Median = {median_dt_us:.2f} us | Std = {std_dt_us:.2f} us")
print("-" * 72)
print("  CODE HISTOGRAM & COVERAGE")
print("-" * 72)
print(f"  Observed Code Range    : {codes.min()} to {codes.max()}  (Mean = {codes.mean():.2f}, Median = {np.median(codes):.1f}, Std = {codes.std():.2f})")
print(f"  Interior Hits (1..254) : {total_interior:,} ({total_interior/len(codes)*100:.2f}%) | Ideal Hits/Bin = {ideal_hits_bin:.2f}")
print(f"  Endpoint Hits (0 & 255): Bin 0 = {hist[0]:,} | Bin 255 = {hist[max_code]:,} ({(hist[0]+hist[max_code])/len(codes)*100:.2f}% total)")
print(f"  Interior Code Coverage : {len(interior_codes) - len(missing_codes)}/{len(interior_codes)} codes ({coverage_pct:.2f}%)")
print(f"  Missing Interior Codes : {missing_codes}")
print(f"  Strictly Monotonic     : {'YES' if is_monotonic else 'NO (missing interior codes present)'}")
print("-" * 72)
print("  STATIC LINEARITY — FULL RANGE (Codes 1..254)")
print("-" * 72)
print(f"  DNL Min / Max          : {np.nanmin(dnl):+.3f} LSB / {np.nanmax(dnl):+.3f} LSB  (at Code {np.nanargmax(dnl)})")
print(f"  DNL Peak |DNL| / RMS   : {peak_dnl:.3f} LSB / {rms_dnl:.3f} LSB")
print(f"  INL Min / Max          : {np.nanmin(inl):+.3f} LSB / {np.nanmax(inl):+.3f} LSB  (at Code {np.nanargmax(inl)})")
print(f"  INL Peak |INL| / RMS   : {peak_inl:.3f} LSB / {rms_inl:.3f} LSB")
print(f"  Static ENOB Estimate   : {enob_full:.2f} bits")
print("-" * 72)
print(f"  STATIC LINEARITY — ACTIVE LINEAR WINDOW (Codes 1..{ACTIVE_MAX_CODE})")
print("-" * 72)
print(f"  DNL Peak |DNL| / RMS   : {active_pk_dnl:.3f} LSB / {active_rms_dnl:.3f} LSB")
print(f"  INL Peak |INL| / RMS   : {active_pk_inl:.3f} LSB / {active_rms_inl:.3f} LSB")
print(f"  Static ENOB (Active)   : {enob_active:.2f} bits")
print("-" * 72)
print("  MAJOR-CARRY TRANSITION DNL")
print("-" * 72)
for label, c in major_carries.items():
    print(f"  {label:<26}: DNL = {dnl[c]:+.3f} LSB  (Hits = {hist[c]:,}) | INL = {inl[c]:+.3f} LSB")
print(sep)
print(f"  Saved per-code metrics -> {OUT_CSV}")

# ==============================================================================
# 5. Generate 5 Separate Individual Figures
# ==============================================================================
plt.rcParams.update({
    "font.size": 11,
    "axes.titlesize": 12,
    "axes.titleweight": "bold",
    "axes.grid": True,
    "grid.alpha": 0.3,
})

saved_files = []

# --- Figure 1: Time-Domain Captured Waveform ---
fig1, ax1 = plt.subplots(figsize=(10, 4.5), dpi=150)
n_show = min(2500, len(codes))
t_ms = (ts_us[:n_show] - ts_us[0]) * 1e-3
ax1.plot(t_ms, codes[:n_show], lw=1.0, color="#1f77b4", label="Captured ADC Code")
ax1.set_title(f"Captured Ramp Waveform (First {n_show:,} Conversions | Mean Rate = {sample_rate_hz:,.0f} S/s)")
ax1.set_xlabel("Elapsed Time (ms)")
ax1.set_ylabel("ADC Output Code (0–255)")
ax1.set_ylim(-8, 265)
ax1.legend(loc="upper right")
fig1.tight_layout()
f1 = os.path.join(OUT_DIR, "1_captured_waveform.png")
fig1.savefig(f1, bbox_inches="tight")
saved_files.append(f1)

# --- Figure 2: Code Density Histogram ---
fig2, ax2 = plt.subplots(figsize=(10, 4.5), dpi=150)
ax2.bar(np.arange(n_codes), hist, width=1.0, color="#2ca02c", alpha=0.85, label="Observed Hits")
ax2.axhline(ideal_hits_bin, color="#d62728", ls="--", lw=1.4, label=f"Ideal Interior ({ideal_hits_bin:.1f} hits/bin)")
ax2.set_title(f"Code Density Histogram (All 256 Bins | Coverage = {coverage_pct:.1f}%)")
ax2.set_xlabel("ADC Code")
ax2.set_ylabel("Hit Count")
ax2.set_xlim(-2, 257)
ax2.set_ylim(0, max(ideal_hits_bin * 3.0, np.percentile(hist[1:255], 98) * 1.3))
ax2.legend(loc="upper right")
fig2.tight_layout()
f2 = os.path.join(OUT_DIR, "2_code_histogram.png")
fig2.savefig(f2, bbox_inches="tight")
saved_files.append(f2)

# --- Figure 3: Static Transfer Characteristic ---
fig3, ax3 = plt.subplots(figsize=(8, 6), dpi=150)
ideal_line = np.arange(n_codes)
measured_code_curve = ideal_line + np.nan_to_num(inl, nan=0.0)
ax3.plot(ideal_line, ideal_line, "k--", lw=1.3, label="Ideal Transfer Curve")
ax3.plot(ideal_line, measured_code_curve, color="#9467bd", lw=1.6, label="Measured (Ideal + INL)")
ax3.set_title("Static Transfer Characteristic (Measured vs. Ideal Code)")
ax3.set_xlabel("Ideal Input Code")
ax3.set_ylabel("Effective Output Code")
ax3.set_xlim(0, 255)
ax3.legend(loc="upper left")
fig3.tight_layout()
f3 = os.path.join(OUT_DIR, "3_transfer_characteristic.png")
fig3.savefig(f3, bbox_inches="tight")
saved_files.append(f3)

# --- Figure 4: Differential Nonlinearity (DNL) ---
fig4, ax4 = plt.subplots(figsize=(10, 4.5), dpi=150)
ax4.bar(interior_codes, dnl[1:max_code], width=1.0, color="#1f77b4", alpha=0.85, label="Measured DNL")
ax4.axhline(0, color="black", lw=0.9)
ax4.axhline(0.5, color="#ff7f0e", ls=":", lw=1.2, label="±0.5 LSB Spec")
ax4.axhline(-0.5, color="#ff7f0e", ls=":", lw=1.2)
ax4.axhline(-1.0, color="#d62728", ls="--", lw=1.1, label="-1.0 LSB (Missing Code)")
ax4.set_title(f"Differential Nonlinearity (Peak |DNL| = {peak_dnl:.2f} LSB, RMS = {rms_dnl:.2f} LSB)")
ax4.set_xlabel("ADC Code (1–254)")
ax4.set_ylabel("DNL (LSB)")
ax4.set_xlim(0, 256)
ax4.set_ylim(-1.3, max(2.0, min(11.0, peak_dnl * 1.15)))
ax4.legend(loc="upper left")
fig4.tight_layout()
f4 = os.path.join(OUT_DIR, "4_dnl_profile.png")
fig4.savefig(f4, bbox_inches="tight")
saved_files.append(f4)

# --- Figure 5: Integral Nonlinearity (INL) ---
fig5, ax5 = plt.subplots(figsize=(10, 4.5), dpi=150)
ax5.plot(np.arange(n_codes), inl, color="#d62728", lw=1.6, label="Full-Range INL")
ax5.axhline(0, color="black", lw=0.9)
ax5.axhline(1.0, color="#ff7f0e", ls=":", lw=1.2, label="±1.0 LSB Reference")
ax5.axhline(-1.0, color="#ff7f0e", ls=":", lw=1.2)
ax5.set_title(f"Integral Nonlinearity (Peak |INL| = {peak_inl:.2f} LSB, RMS = {rms_inl:.2f} LSB)")
ax5.set_xlabel("ADC Code (0–255)")
ax5.set_ylabel("INL (LSB)")
ax5.set_xlim(0, 255)
ax5.legend(loc="upper left")
fig5.tight_layout()
f5 = os.path.join(OUT_DIR, "5_inl_profile.png")
fig5.savefig(f5, bbox_inches="tight")
saved_files.append(f5)

print(f"  Saved {len(saved_files)} individual plots in ./{OUT_DIR}/:")
for path in saved_files:
    print(f"    - {path}")

plt.show()