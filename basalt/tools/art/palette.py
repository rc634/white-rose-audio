"""vibecode palette v2 — hand-authored ramps in OKLCH.

Design rules
  * Ramps *travel* across hue, not just lightness: shadows sink toward
    violet/blue/teal, highlights warm toward yellow/cream.
  * Ramps borrow each other's hues (foliage shadows are sea-blue, ember
    shadows are plum, earth shadows are mauve) so colours interplay.
  * Most of the palette is muted; a small 'accent' set carries the
    psychedelic punch. Even the greys carry chroma.
Each step is (L, C, h): lightness 0-1, chroma, hue in degrees.
"""
import math


# ---------- OKLCH -> sRGB ----------
def _oklab_to_linear(L, a, b):
    l_ = L + 0.3963377774 * a + 0.2158037573 * b
    m_ = L - 0.1055613458 * a - 0.0638541728 * b
    s_ = L - 0.0894841775 * a - 1.2914855480 * b
    l, m, s = l_ ** 3, m_ ** 3, s_ ** 3
    return (
        +4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
        -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
        -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s,
    )


def _to_srgb(v):
    v = min(max(v, 0.0), 1.0)
    return 12.92 * v if v <= 0.0031308 else 1.055 * v ** (1 / 2.4) - 0.055


def oklch(L, C, h):
    """OKLCH -> (r,g,b) 0-255; reduces chroma until inside sRGB gamut."""
    while True:
        a, b = C * math.cos(math.radians(h)), C * math.sin(math.radians(h))
        lin = _oklab_to_linear(L, a, b)
        if all(-1e-4 <= v <= 1.0001 for v in lin) or C < 0.002:
            return tuple(int(round(_to_srgb(v) * 255)) for v in lin)
        C -= 0.002


# ---------- ramps (dark -> light) ----------
SPEC = {
    # deep shared darks: never black, always tinted
    "night":   [(0.14, 0.035, 295), (0.19, 0.045, 280), (0.21, 0.040, 225), (0.24, 0.040, 180)],

    # --- colour families (hue travels a long way) ---
    "ember":   [(0.25, 0.070, 335), (0.37, 0.120, 12), (0.51, 0.150, 30),
                (0.66, 0.145, 52), (0.80, 0.110, 74), (0.92, 0.055, 92)],
    "foliage": [(0.25, 0.050, 235), (0.36, 0.070, 195), (0.48, 0.095, 160),
                (0.61, 0.115, 138), (0.75, 0.120, 118), (0.88, 0.090, 102)],
    "sea":     [(0.24, 0.065, 278), (0.35, 0.095, 258), (0.48, 0.100, 232),
                (0.62, 0.095, 208), (0.77, 0.085, 186), (0.90, 0.050, 165)],
    "bloom":   [(0.28, 0.085, 300), (0.41, 0.120, 322), (0.56, 0.130, 348),
                (0.71, 0.105, 12), (0.85, 0.065, 42)],
    "honey":   [(0.32, 0.065, 28), (0.46, 0.090, 50), (0.61, 0.115, 70),
                (0.76, 0.125, 88), (0.89, 0.095, 100)],

    # --- muted families (the Stardew / Metal Slug backbone) ---
    "stone":   [(0.22, 0.025, 290), (0.33, 0.030, 272), (0.45, 0.030, 250), (0.57, 0.025, 215),
                (0.69, 0.025, 140), (0.81, 0.028, 95), (0.93, 0.022, 88)],
    "earth":   [(0.25, 0.040, 340), (0.35, 0.060, 22), (0.46, 0.070, 42),
                (0.58, 0.072, 58), (0.71, 0.062, 72), (0.83, 0.050, 84)],
    "olive":   [(0.28, 0.035, 175), (0.40, 0.050, 135), (0.52, 0.062, 112),
                (0.65, 0.065, 100), (0.79, 0.055, 94)],
    "mauve":   [(0.30, 0.040, 318), (0.44, 0.052, 338), (0.58, 0.052, 355),
                (0.72, 0.045, 20), (0.85, 0.035, 50)],
    "dusk":    [(0.27, 0.030, 245), (0.39, 0.040, 222), (0.52, 0.045, 200),
                (0.66, 0.042, 180), (0.80, 0.032, 160)],
    "skin":    [(0.44, 0.075, 32), (0.60, 0.080, 45), (0.76, 0.062, 60), (0.87, 0.042, 72)],

    # --- ground tones: in-between steps for big surfaces that should sit back
    "soil":    [(0.32, 0.060, 20), (0.42, 0.068, 40), (0.53, 0.070, 56)],     # earth, a touch deeper
    "umber":   [(0.165, 0.035, 312), (0.215, 0.036, 332), (0.255, 0.040, 352)],  # warm dark brown-purple

    "poppy":   [(0.40, 0.150, 18), (0.53, 0.190, 25), (0.67, 0.165, 34)],        # a true warm red

    # --- accents: use sparingly, they are the psychedelic spice ---
    "accent":  [(0.58, 0.200, 302), (0.66, 0.215, 355), (0.82, 0.135, 200),
                (0.88, 0.180, 128), (0.91, 0.150, 98)],
}

RAMPS = {k: [oklch(*s) for s in v] for k, v in SPEC.items()}
ORDER = list(RAMPS.keys())
COLORS = [col for k in ORDER for col in RAMPS[k]]


def c(name, i):
    """Look up a palette colour: c('foliage', 2). Negative index ok."""
    return RAMPS[name][i]


if __name__ == "__main__":
    print(len(COLORS), "colours,", len(set(COLORS)), "unique")
    for k in ORDER:
        print(f"{k:8s}", " ".join("#%02x%02x%02x" % x for x in RAMPS[k]))
