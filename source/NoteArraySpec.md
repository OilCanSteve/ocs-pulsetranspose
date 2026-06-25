# makeRecursiveNoteArray Specification

## Purpose
`makeRecursiveNoteArray()` builds the final note array from an **instructed sequence** of `(offset_n, duration_n)` pairs.

Pairs are processed in order, using **1-based pair indexing** for repetition references.

---

## Input Model
- There are up to 40 `(offset, duration)` pairs.
- Pair `k` is:
  - `offset = offset_n` (first item)
  - `duration = duration_n` (second item)
- Processing stops at the first pair where `duration == 0`.

---

## Rules

### 1) Positive duration (`duration > 0`)
Interpret `offset` as a note value.

Append `offset` to the output `duration` times.

Example pair:
- `(3, 2)` appends: `3, 3`

### 2) Negative duration (`duration < 0`)
Interpret `offset` as a **1-based pair index** in the instructed sequence.

Current pair index = `i`.

- Referenced range is from pair `offset` through pair `i - 1` (inclusive).
- Resolve that referenced range using the same rules (including negative durations), i.e. **recursive behavior**.
- Let `segment` be the resulting resolved notes for that range.
- Append `segment` exactly `abs(duration)` times.

So `(offset, -N)` means: replay the resolved output of pairs `[offset .. i-1]` exactly `N` times.

---

## Recursion Requirement
Replayed ranges can include prior repetition commands. Those must be fully resolved recursively.

This allows patterns like replaying a region that itself contains earlier replays.

---

## Worked Examples

### Example A (no repeats)
Instructed pairs:

`1,1,2,1,3,2,4,2`

Resolved:

`1,2,3,3,4,4`

### Example B (single replay command)
Instructed pairs:

`1,1,2,1,1,-2,3,2,4,2`

Resolved:

`1,2,1,2,1,2,3,3,4,4`

### Example C (recursive replay)
Instructed pairs:

`1,1,2,1,1,-2,3,2,4,2,1,-1`

Resolved:

`1,2,1,2,1,2,3,3,4,4,1,2,1,2,1,2,3,3,4,4`

### Example D (pair-index interpretation clarified)
Instructed pairs:

`1,1,2,2,1,-2,3,1,4,1,4,-1`

Interpretation:
- Pairs 1..2 (`1,1,2,2`) resolve to `1,2,2`.
- Pair 3 (`1,-2`) replays pairs 1..2 twice, adding `1,2,2,1,2,2`.
- Pairs 4..5 (`3,1,4,1`) add `3,4`.
- Pair 6 (`4,-1`) replays pairs 4..5 once, adding `3,4`.

Resolved:

`1,2,2,1,2,2,1,2,2,3,4,3,4`

### Example E (replay everything so far)
Instructed pairs:

`1,1,2,2,1,-2,3,1,4,1,4,-1,1,-1`

Last pair (`1,-1`) replays pairs 1..6 once (the full sequence built so far).

Resolved:

`1,2,2,1,2,2,1,2,2,3,4,3,4,1,2,2,1,2,2,1,2,2,3,4,3,4`

---

## Constraints from UI/Ports
- `Offset_n` maximum: `40`
- `Duration_n` minimum: `-10`

These ranges are intended to support pair-index referencing and repeat counts.
