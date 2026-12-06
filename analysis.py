import csv
import statistics
from collections import defaultdict

def analyze(filename, category, output):
    groups = defaultdict(list)

    with open(filename) as f:
        for row in csv.DictReader(f):
            key = (row["method"], int(row[category]))
            groups[key].append(float(row["time_ms"]))

    print("\n" + filename)
    print("-" * 90)

    with open(output, "w") as f:
        writer = csv.writer(f)

        writer.writerow([
            "method", category, "trials",
            "mean_ms", "median_ms", "std_dev_ms",
            "min_ms", "max_ms"
        ])

        for (method, size), values in sorted(groups.items()):
            mean = statistics.mean(values)
            median = statistics.median(values)
            sd = statistics.stdev(values)

            writer.writerow([
                method, size, len(values),
                round(mean, 6),
                round(median, 6),
                round(sd, 6),
                round(min(values), 6),
                round(max(values), 6)
            ])

            print(
                f"{method:15} {size:3} MiB | "
                f"Mean: {mean:.4f} ms | "
                f"Median: {median:.4f} | "
                f"SD: {sd:.4f} | "
                f"Min: {min(values):.4f} | "
                f"Max: {max(values):.4f}"
            )

analyze(
    "results/file_io_results.csv",
    "size_mib",
    "results/file_io_summary.csv"
)

analyze(
    "results/process_results.csv",
    "memory_mib",
    "results/process_summary.csv"
)

print("\nStatistical analysis completed successfully.")
