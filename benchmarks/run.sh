set -euo pipefail

output=$(mktemp build/release/benchmark.XXXXXX)
trap 'rm -f "$output"' EXIT

./build/release/index_times "$@" > "$output"
./build/release/index_memory "$@" | tail -n +2 >> "$output"
mv "$output" build/release/benchmarks.csv
echo build/release/benchmarks.csv
