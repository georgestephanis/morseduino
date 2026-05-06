# Iambic Keying Reference

Source: "Iambic Keying – Debunking the Myth" by Marshall G. Emm, N1FN
Published by CWops: https://cwops.org/wp-content/uploads/2018/06/iambicmyth.pdf

---

## Key Definitions

**Electronic keyer** — a device that generates dots or dashes depending on which of two input switches is closed. Automatic dot/dash keyers became practical with transistors in the late 1950s.

**Paddle** — the switching device attached to a keyer. Can be:

- _Single-lever_: rocks left (dash) or right (dot), one movement at a time.
- _Dual-lever_: two independent levers, one for dots (thumb) and one for dashes (fingers). Can be "squeezed" so both close simultaneously.

**Iambic keyer** — an electronic keyer that responds to both levers being closed simultaneously (a "squeeze") by sending a continuous alternating dit-dah-dit-dah sequence. The name comes from the iambic meter in poetry (unstressed–STRESSED, "di-DAH di-DAH"). Pressing the dash lever first produces the reverse rhythm (dah-dit), which is technically _trochaic_ — so "iambic keyer" is a bit of a misnomer.

Important: **"iambic" describes the keyer behavior, not the paddle.** An iambic keyer works perfectly well with a single-lever paddle (without ever squeezing), and a dual-lever paddle can be used with a non-iambic keyer.

**Iambic / squeeze keying** — two techniques:

1. _True squeeze_: hold both levers closed; the keyer sends alternating elements starting with whichever lever closed first.
2. _Character insertion_: hold one lever closed and briefly tap the other to insert the opposite element mid-sequence (e.g., sending F by holding the dot lever and tapping in the dash).

---

## Efficiency Analysis (K7QO keystroke study)

Chuck Adams (K7QO) counted the hand motions required to send all 26 letters and 10 digits:

| Device                      | Keystrokes | Reduction vs. previous |
| --------------------------- | ---------- | ---------------------- |
| Straight key                | 132        | —                      |
| Semi-automatic bug          | 87         | −34%                   |
| Non-iambic electronic keyer | 73         | −16%                   |
| Iambic electronic keyer     | 65         | −11%                   |

The big gains come from moving to _any_ electronic keyer. The marginal gain from enabling iambic is only ~11% — and that assumes you send the entire alphabet and all digits equally.

---

## Why the Real Benefit Is Much Smaller

Morse code was intentionally designed so the most common letters are the shortest (Vail's optimization). Iambic squeezing only helps on letters that have _alternating dots and dashes_:

**Squeezable letters:** C, F, K, L, Q, R, Y

**Most frequent English letters:** E, T, A, O, I, N, S, H, R, D, L, U

Only **L** and **R** overlap. In real plain-text QSO traffic the practical efficiency gain is estimated at roughly **4–6%**, not 11%.

---

## The Speed Problem

Each squeeze attempt must land inside a precise _timing gate_ that narrows as speed increases:

| Speed  | Duration of one dit + space |
| ------ | --------------------------- |
| 5 WPM  | ~500 ms                     |
| 20 WPM | ~100 ms                     |
| 40 WPM | ~60 ms                      |
| 50 WPM | very hard to hit reliably   |

At high speeds the gates become so narrow that reliable squeeze keying is effectively impossible. Many experienced high-speed operators revert to non-iambic technique, use single-lever paddles, or physically lock their dual-lever paddles so they cannot squeeze.

---

## The Ergonomic Argument Cuts Both Ways

Squeezing a dual-lever paddle requires the thumb and fingers to move _independently and very precisely_ at the same time.

By contrast, single-lever or non-iambic dual-lever operation allows the hand to rock on the heel of the palm, using the large, strong forearm muscles. This is more sustainable and friendlier for operators with arthritis or wrist issues.

Dual-lever paddles do offer two minor non-iambic advantages:

- Independent spring tension adjustment per lever (useful when transitioning from a bug).
- At very high speeds, one lever can begin moving before the other has fully returned.

---

## The Author's Conclusion

Iambic keying originated as a programmer noticing an unused logic state in a keyer (dot-on, dash-on, both-on, neither-on) and filling it in. It is clever, and it has a certain "cool factor," but:

- The efficiency gain in real QSO text is ~5% — imperceptible in practice.
- Learning squeeze keying reliably takes significant effort that outweighs the savings.
- At higher speeds it imposes a practical speed ceiling.
- Manufacturers and designers compounded the confusion by introducing Mode A vs. Mode B variants, giving operators something to debate while never questioning whether iambic keying was worth the effort in the first place.

The recommendation is to learn good non-iambic paddle technique first. If iambic squeeze is added later, treat it as an occasional tool for a handful of characters rather than the primary sending method.

---

## Implications for This Project

- The current sketch registers symbols on **paddle release** and treats the two paddles independently — this is correct for both single-lever simulation and non-iambic dual-lever use.
- True iambic squeeze behavior (both-held → alternating sequence) is **not currently implemented** and per the above analysis is **optional and low priority**.
- If iambic mode is added later, it should be a **selectable mode** (default off), because many experienced operators actively prefer to disable it.
- See [TODO.md](TODO.md) for the iambic keyer TODO item.
