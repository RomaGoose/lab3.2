set -euo pipefail

results=benchmarks/results
mkdir -p "$results"
output=$(mktemp "$results/.benchmark.XXXXXX")
trap 'rm -f "$output"' EXIT

./build/release/index_times "$@" > "$output"
./build/release/index_memory "$@" | tail -n +2 >> "$output"
mv "$output" "$results/benchmarks.csv"
echo "$results/benchmarks.csv"
