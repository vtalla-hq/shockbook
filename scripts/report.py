"""Draws the charts and rewrites the generated tables in README.md from the files in results/."""
import csv
import re
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

ROOT = Path(__file__).resolve().parent.parent
RESULTS = ROOT / "results"
INK, MUTED, GRID = "#191919", "#666666", "#e4e4e4"
BLUE, ORANGE, AQUA = "#257de0", "#f47230", "#00b894"
plt.rcParams.update({"font.size": 10, "text.color": INK, "axes.labelcolor": MUTED, "xtick.color": MUTED,
                     "ytick.color": INK, "axes.edgecolor": GRID, "axes.spines.top": False,
                     "axes.spines.right": False, "svg.hashsalt": "shockbook"})


def read(name):
    with open(RESULTS / f"{name}.csv", newline="") as f:
        return list(csv.DictReader(f))


def table(header, rows):
    lines = ["| " + " | ".join(header) + " |", "|" + "---|" * len(header)]
    return "\n".join(lines + ["| " + " | ".join(map(str, r)) + " |" for r in rows])


def ms(us):
    return f"{float(us) / 1000:.3g} ms"


def break_even_chart(rows):
    scenarios = ["Snipers 50 us faster (N = 3)", "Snipers 50 us faster (N = 1)"]
    titles = ["Three snipers", "One sniper"]
    fig, axes = plt.subplots(1, 2, figsize=(10, 5.2), sharey=True)
    for ax, scenario, title in zip(axes, scenarios, titles):
        picked = [r for r in rows if r["scenario"] == scenario]
        costs = [float(r["noise_cost"]) for r in picked]
        ax.barh([r["design"].replace(" us", " µs") for r in picked], costs, height=0.6, color=BLUE)
        for y, (cost, r) in enumerate(zip(costs, picked)):
            ax.text(cost + 0.3, y, f"{cost:.2f}", va="center")
            ax.text(29, y, ms(r["noise_wait_us"]), va="center", ha="right", color=MUTED)
        ax.text(29, -0.85, "mean wait", ha="right", color=MUTED)
        ax.set_title(title, loc="left", fontsize=11)
        ax.set_xlim(0, 29)
        ax.set_xticks(range(0, 21, 5))
        ax.set_xlabel("ticks per unit paid by ordinary traders")
        ax.tick_params(length=0)
        ax.grid(axis="x", color=GRID, linewidth=0.8)
        ax.set_axisbelow(True)
    axes[0].invert_yaxis()
    fig.suptitle("Cost of trading at the smallest spread that does not lose the market maker money\n", x=0.01, ha="left", fontsize=13, weight="bold")
    fig.text(0.01, 0.915, "Snipers react 50 µs faster; jumps are 100 ticks. The half spread cannot go below 1 tick.", color=MUTED)
    fig.tight_layout(rect=(0, 0, 1, 0.96))
    fig.savefig(RESULTS / "break_even.png", dpi=150)
    plt.close(fig)


def fixed_spread_chart(rows):
    fig, ax = plt.subplots(figsize=(8, 4.4))
    gaps = ["-20", "0", "50", "200"]
    for i, (bump, colour, marker) in enumerate([("10", BLUE, "o"), ("60", ORANGE, "s"), ("500", AQUA, "^")]):
        picked = {r["gap_us"]: r for r in rows if (r["jump"], r["snipers"], r["bump_us"]) == ("100", "3", bump)}
        ax.errorbar([x + (i - 1) * 0.18 for x in range(4)], [float(picked[g]["difference"]) for g in gaps],
                    yerr=[float(picked[g]["half_width95"]) for g in gaps], fmt=marker, markersize=8, color=colour,
                    capsize=3, label=f"D = {bump} µs")
    ax.set_xticks(range(4), ["maker 20 µs faster", "equal", "snipers 50 µs faster", "snipers 200 µs faster"])
    ax.set_ylabel("tick-units per news event")
    ax.set_ylim(-60, 1000)
    ax.grid(axis="y", color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    ax.tick_params(length=0)
    ax.legend(frameon=False, loc="upper left")
    ax.set_title("Market maker's gain from a speed bump at a fixed spread", loc="left", fontsize=13, weight="bold", pad=24)
    ax.text(0, 1.03, "Paired difference with 95% intervals (most are smaller than the marker). J = 100, s = 10, N = 3.",
            transform=ax.transAxes, color=MUTED)
    fig.tight_layout()
    fig.savefig(RESULTS / "fixed_spread.png", dpi=150)
    plt.close(fig)


def bench_row(label, name):
    text = (RESULTS / name).read_text()
    pick = lambda pattern: re.search(pattern, text).group(1)
    latency = pick(r"(Latency\S*_median.*)")
    return [label, pick(r"Throughput\S*_median.*items_per_second=([\d.]+M)/s")] + [
        re.search(rf"{key}_ns=([\d.]+)", latency).group(1) for key in (r"\bp50", r"p99", r"p99\.9", "timer_p50")]


def main():
    known, summary, fixed, even = (read(n) for n in ("known_answers", "design_summary", "fixed_spread", "break_even"))
    break_even_chart(even)
    fixed_spread_chart(fixed)

    tables = {
        "break_even": table(
            ["Scenario", "Design", "Break-even half spread (range)", "Maker P&L there", "Snipe rate", "Cost per unit", "Mean wait"],
            [[r["scenario"], r["design"], f"{r['break_even']} ({r['low']}-{r['high']})", f"{float(r['maker_at_break_even']):.0f} ± {float(r['half_width95']):.0f}", f"{float(r['snipe_rate']):.1%}",
              f"{float(r['noise_cost']):.2f}", ms(r["noise_wait_us"])] for r in even
             if r["scenario"].startswith("Snipers")]),
        "summary": table(
            ["Design", "Snipe rate", "Maker vs noise", "Maker vs snipers", "Maker trading P&L (95%)", "Two-sided",
             "Recovery", "Noise cost", "Noise wait"],
            [[r["design"], f"{float(r['snipe_rate']):.1%}", f"{float(r['maker_from_noise']):.0f}",
              f"{float(r['maker_from_snipers']):z.0f}", f"{float(r['maker_trading']):.0f} ± {float(r['half_width95']):.1f}",
              f"{float(r['two_sided_share']):.3%}", ms(r["recovery_us"]), f"{float(r['noise_cost']):.2f}",
              ms(r["noise_wait_us"])] for r in summary]),
        "fixed": table(
            ["Jump", "Maker is slower by", "Bump D", "Snipe rate, continuous", "Snipe rate, bump", "Maker gain from bump (95%)"],
            [[r["jump"], f"{r['gap_us']} µs", f"{r['bump_us']} µs", f"{float(r['snipe_continuous']):.1%}",
              f"{float(r['snipe_bump']):.1%}", f"{float(r['difference']):z.2f} ± {float(r['half_width95']):.2f}"]
             for r in fixed if r["snipers"] == "3" and (r["jump"] == "100" or (r["jump"], r["gap_us"]) == ("10", "50"))]),
        "known": table(
            ["Case", "Expected", "Measured", "Allowed (99%)"],
            [[r["case"], f"{float(r['expected']):.4f}", f"{float(r['measured']):.4f}", f"± {float(r['tolerance99']):.4f}"]
             for r in known]),
        "bench": table(
            ["Version", "Orders/s", "p50 (ns)", "p99 (ns)", "p99.9 (ns)", "Timer overhead, p50 (ns)"],
            [bench_row("Baseline", "bench_baseline.txt"), bench_row("Index load factor 0.25", "bench_optimized.txt")]),
    }
    readme = (ROOT / "README.md").read_text(encoding="utf-8")
    for name, body in tables.items():
        readme, count = re.subn(rf"(<!-- {name} -->\n).*?(<!-- /{name} -->)", lambda m: m[1] + body + "\n" + m[2], readme,
                                flags=re.S)
        assert count == 1, f"README.md needs exactly one {name} block"
    (ROOT / "README.md").write_text(readme, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
