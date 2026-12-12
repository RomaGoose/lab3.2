import argparse
import csv
from collections import defaultdict
from pathlib import Path
from statistics import median

try:
    import matplotlib
except ModuleNotFoundError as error:
    if error.name != "matplotlib":
        raise
    raise SystemExit(
        "Для построения графиков нужен Matplotlib. "
        "Запустите just plot, чтобы установить его в локальное окружение проекта."
    ) from None

matplotlib.use("Agg")
import matplotlib.pyplot as plt


TIME_PLOTS = {
    ("build", "ns"): ("Построение индекса", "Время, мс", 1_000_000),
    ("insert", "ns"): ("Вставка", "Время на запись, нс", 1),
    ("remove", "ns"): ("Удаление", "Время на запись, нс", 1),
    ("exact", "ns"): ("Точный поиск", "Время на запрос, нс", 1),
    ("prefix", "ns"): ("Префиксный поиск", "Время на запрос, нс", 1),
}
MEMORY_PLOTS = {
    ("build", "bytes"): ("Занятая память", "Объём, КиБ", 1024),
    ("build", "allocations"): ("Число выделений", "Число выделений, шт.", 1),
}
DISTRIBUTIONS = {"rare": "Редкие повторы", "frequent": "Частые повторы"}
ORDERS = {
    "shuffled": "Случайный порядок",
    "ascending": "Возрастающий порядок",
    "descending": "Убывающий порядок",
}
INDEX_STYLES = {
    "avl": dict(label="AVL", color="#2166ac", linestyle="-", marker="o"),
    "hash": dict(label="hash_map", color="#b34b00", linestyle="--", marker="s",
                 markerfacecolor="none", markersize=8),
}


def read_results(path):
    timings = defaultdict(lambda: defaultdict(list))
    memory = defaultdict(lambda: defaultdict(list))
    plots = TIME_PLOTS | MEMORY_PLOTS
    with path.open(encoding="utf-8", newline="") as source:
        rows = csv.DictReader(source)
        for row in rows:
            seed = int(row["seed"])
            size = int(row["size"])
            distribution = row["distribution"]
            order = row["order"]
            index = row["index"]
            metric = (row["operation"], row["unit"])
            count = int(row["count"])
            value = int(row["value"])
            if (distribution not in DISTRIBUTIONS or order not in ORDERS
                    or index not in INDEX_STYLES or metric not in plots
                    or min(size, count, value) < 0):
                raise ValueError(f"некорректный замер в строке {rows.line_num}")
            if metric[0] in ("insert", "remove"):
                if count == 0:
                    continue
                value /= count
            if metric in MEMORY_PLOTS:
                memory[seed][(distribution, metric), index, size].append(value)
            else:
                timings[seed, distribution, order][metric, index, size].append(value)

    if not timings and not memory:
        raise ValueError("CSV не содержит замеров")
    return timings, memory


def plot_results(results, plots, title, path):
    sizes = sorted({size for _, _, size in results})
    positions = range(len(sizes))
    row_count = (len(plots) + 1) // 2
    figure, axes = plt.subplots(row_count, 2, figsize=(10, 3 * row_count + 0.6),
                                sharex=True, layout="constrained")
    for axis, (metric, (name, unit, divisor)) in zip(axes.flat, plots.items()):
        points = []
        for index, style in INDEX_STYLES.items():
            samples = [results.get((metric, index, size)) for size in sizes]
            values = [median(group) / divisor if group else float("nan")
                      for group in samples]
            if any(samples):
                axis.plot(positions, values, **style)
                points.extend(value for value in values if value >= 0)
        axis.set_title(name)
        axis.set_xlabel("Количество записей")
        axis.set_ylabel(unit)
        axis.set_xticks(positions, labels=sizes)
        axis.tick_params(axis="x", labelbottom=True)
        if points and min(points) > 0:
            axis.set_yscale("log")
            if max(points) < 10 * min(points):
                axis.yaxis.set_major_locator(matplotlib.ticker.MaxNLocator(5))
                axis.yaxis.set_major_formatter("{x:g}")
                axis.minorticks_off()
        elif points and max(points) > 0:
            axis.set_yscale("symlog", linthresh=min(x for x in points if x > 0))
            axis.set_ylim(bottom=0)
        axis.grid(alpha=0.25)
        if points:
            axis.legend()
        else:
            axis.text(0.5, 0.5, "Нет замеров", transform=axis.transAxes,
                      ha="center", va="center")

    for axis in list(axes.flat)[len(plots):]:
        axis.set_axis_off()
    figure.suptitle(title)
    figure.savefig(path, dpi=180)
    plt.close(figure)


def main():
    parser = argparse.ArgumentParser(description="Построить PNG-графики из CSV бенчмарков.")
    default_output = Path("benchmarks/results")
    parser.add_argument("csv", type=Path, nargs="?", default=default_output / "benchmarks.csv",
                        help="CSV с замерами (по умолчанию %(default)s)")
    parser.add_argument("--output", type=Path, default=default_output,
                        help="каталог графиков (по умолчанию %(default)s)")
    args = parser.parse_args()

    try:
        timings, memory = read_results(args.csv)
        for (seed, distribution, order), series in sorted(timings.items()):
            directory = args.output / f"seed-{seed}-{distribution}-{order}"
            directory.mkdir(parents=True, exist_ok=True)
            subtitle = f"{DISTRIBUTIONS[distribution]} · {ORDERS[order]} · seed {seed}"
            plot_results(series, TIME_PLOTS, f"Медиана времени · логарифмическая шкала Y\n{subtitle}",
                         directory / "timings.png")
        for seed, series in sorted(memory.items()):
            args.output.mkdir(parents=True, exist_ok=True)
            panels = {
                (distribution, metric): (f"{label} · {name}", unit, divisor)
                for distribution, label in DISTRIBUTIONS.items()
                for metric, (name, unit, divisor) in MEMORY_PLOTS.items()
            }
            plot_results(series, panels,
                         f"Память при построении · seed {seed} · логарифмическая шкала Y\n"
                         "Медиана по порядкам вставки",
                         args.output / f"seed-{seed}-memory.png")
    except (OSError, KeyError, TypeError, ValueError, csv.Error) as error:
        parser.exit(1, f"Ошибка: {error}\n")

    print(args.output)


if __name__ == "__main__":
    main()
