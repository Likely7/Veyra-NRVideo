"""Percentile calculations shared by the physical frame pacing gates."""

import math


SLIDING_WINDOW_SECONDS = 10.0
SLIDING_WINDOW_STEP_SECONDS = 0.5
MIN_SLIDING_INTERVALS = 60


def percentile_p99(values: list[float]) -> float | None:
    """99th percentile matching FramePaceWindow: ceil(0.99 * N) - 1."""
    if not values:
        return None
    return sorted(values)[math.ceil(0.99 * len(values)) - 1]


def sliding_10s_low1_fps(
    timed_intervals: list[tuple[float, float]],
    window_sec: float = SLIDING_WINDOW_SECONDS,
    *,
    require_full_window: bool = False,
) -> tuple[float | None, float | None]:
    """Return worst 10-second and full-run low FPS from measured intervals."""
    if not timed_intervals:
        return None, None
    p99_all = percentile_p99([dt for _, dt in timed_intervals if dt > 0.0])
    full_low1 = 1000.0 / p99_all if p99_all else None
    fallback = None if require_full_window else full_low1

    t_start = timed_intervals[0][0]
    t_end = timed_intervals[-1][0]
    if t_end - t_start < window_sec:
        return fallback, full_low1
    t_cursor = t_start + window_sec
    worst_low1 = None
    lo = hi = 0
    n = len(timed_intervals)
    while t_cursor <= t_end + 1e-6:
        win_start = t_cursor - window_sec
        while hi < n and timed_intervals[hi][0] <= t_cursor:
            hi += 1
        while lo < hi and timed_intervals[lo][0] < win_start:
            lo += 1
        if hi - lo >= MIN_SLIDING_INTERVALS:
            p99 = percentile_p99([dt for _, dt in timed_intervals[lo:hi] if dt > 0.0])
            if p99:
                fps = 1000.0 / p99
                if worst_low1 is None or fps < worst_low1:
                    worst_low1 = fps
        t_cursor += SLIDING_WINDOW_STEP_SECONDS

    return worst_low1 if worst_low1 is not None else fallback, full_low1
