import csv
import numpy as np

codes = []
with open("hardware_adc_data.csv", "r") as f:
    reader = csv.DictReader(f)
    for row in reader:
        if int(row["Channel"]) == 0:
            codes.append(int(row["Code"]))

codes = np.array(codes, dtype=int)
counts = np.bincount(codes, minlength=256)

min_code = int(codes.min())
max_code = int(codes.max())
print(f"Total samples (Ch 0): {len(codes)}")
print(f"Observed code range:  {min_code} to {max_code}")

# Trim the two extreme endpoint bins (min_code and max_code) to avoid ramp-peak dwell distortion
interior_bins = np.arange(min_code + 1, max_code)
interior_counts = counts[interior_bins]
ideal_hits = np.mean(interior_counts)

dnl = (interior_counts / ideal_hits) - 1.0
inl = np.cumsum(dnl)
# Endpoint-fit INL (zero error at first and last interior transition)
inl = inl - np.linspace(0, inl[-1], len(inl))

missing = interior_bins[interior_counts == 0]

print(f"Ideal hits/bin:       {ideal_hits:.2f}")
print(f"Missing interior codes: {missing.tolist() if len(missing) else 'None'}")
print(f"DNL min / max (LSB):  {dnl.min():+.3f} / {dnl.max():+.3f}  (Peak |DNL|: {np.max(np.abs(dnl)):.3f} LSB)")
print(f"INL min / max (LSB):  {inl.min():+.3f} / {inl.max():+.3f}  (Peak |INL|: {np.max(np.abs(inl)):.3f} LSB)")

np.savetxt("dnl_inl_results.csv",
           np.column_stack((interior_bins, interior_counts, dnl, inl)),
           delimiter=",", header="Code,Hits,DNL_LSB,INL_LSB", comments="")
print("Saved per-code results to dnl_inl_results.csv")