
"""
Grid heatmap from a CSV of x,y,value rows.

CSV format (no header), one cell per line:
    x,y,value
    1,2,0.4194
    1,3,0.5339
    ...

- x and y are 1-indexed integers.
- The grid size is taken from the largest x or y in the file (or set N yourself).
- Any (x, y) pair not in the file (e.g. x == y) is left blank.

Requires: numpy, matplotlib   (pip install numpy matplotlib)
"""

import csv
import numpy as np
import matplotlib.pyplot as plt


def load_xyz_csv(path, n=None):
    """Read x,y,value rows into an n x n grid. grid[y-1, x-1] = value."""
    rows = []
    with open(path, newline="") as f:
        for line in csv.reader(f):
            if not line or not line[0].strip():
                continue  # skip blank lines
            try:
                x, y, v = int(line[0]), int(line[1]), float(line[2])
            except ValueError:
                continue  # skip a header row if there is one
            rows.append((x, y, v))

    if not rows:
        raise ValueError(f"No x,y,value rows found in {path}")

    if n is None:
        n = max(max(x, y) for x, y, _ in rows)

    grid = np.full((n, n), np.nan)
    for x, y, v in rows:
        if not (1 <= x <= n and 1 <= y <= n):
            raise ValueError(f"({x}, {y}) is outside 1..{n}")
        grid[y - 1, x - 1] = v
    return grid


def plot_grid(grid, title="", xlabel="x", ylabel="y", cbar_label="Value",
              cmap="Blues", annotate=False, fmt="{:.2f}", save_path=None):
    n = grid.shape[0]
    fig, ax = plt.subplots(figsize=(9, 8))

    # origin="lower" puts y=1 at the bottom; extent centers cells on integers
    im = ax.imshow(np.ma.masked_invalid(grid), cmap=cmap, origin="lower",
                   extent=(0.5, n + 0.5, 0.5, n + 0.5), interpolation="nearest")

    ax.set_facecolor("#d9d9d9")  # missing cells (e.g. x == y) show as gray

    ticks = np.arange(1, n + 1)
    ax.set_xticks(ticks)
    ax.set_yticks(ticks)
    ax.set_xlabel(xlabel)
    ax.set_ylabel(ylabel)
    if title:
        ax.set_title(title, loc="left")

    # thin white gaps between cells
    ax.set_xticks(np.arange(0.5, n + 1), minor=True)
    ax.set_yticks(np.arange(0.5, n + 1), minor=True)
    ax.grid(which="minor", color="white", linewidth=1)
    ax.tick_params(which="minor", length=0)
    for s in ax.spines.values():
        s.set_visible(False)

    cbar = fig.colorbar(im, ax=ax, fraction=0.046, pad=0.04)
    cbar.set_label(cbar_label)
    cbar.outline.set_visible(False)

    # optional numbers in each cell (text color flips for readability)
    if annotate:
        vmin, vmax = np.nanmin(grid), np.nanmax(grid)
        mid = (vmin + vmax) / 2
        for y in range(n):
            for x in range(n):
                v = grid[y, x]
                if np.isnan(v):
                    continue
                ax.text(x + 1, y + 1, fmt.format(v), ha="center", va="center",
                        fontsize=6, color="white" if v > mid else "black")

    # hovering in the interactive window shows x, y and the cell value
    def format_coord(xc, yc):
        x, y = int(round(xc)), int(round(yc))
        if 1 <= x <= n and 1 <= y <= n:
            v = grid[y - 1, x - 1]
            return f"x={x}, y={y}, value={'—' if np.isnan(v) else f'{v:.4g}'}"
        return ""
    ax.format_coord = format_coord

    fig.tight_layout()
    if save_path:
        fig.savefig(save_path, dpi=150)
    plt.show()


def main():
    grid = load_xyz_csv("data.csv")        # grid size comes from the data
    # grid = load_xyz_csv("data.csv", n=24)  # or force a 24 x 24 grid

    plot_grid(grid, title="", xlabel="x", ylabel="y", cbar_label="Value",
              annotate=False, save_path="grid_heatmap.png")


if __name__ == "__main__":
    main()
