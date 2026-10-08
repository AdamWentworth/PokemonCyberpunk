"""Check the retail message feather against the same frame without its HUD."""

import math


def check_message_panel(actual: bytes, background: bytes, width: int, height: int,
                        lines: int) -> dict:
    assert len(actual) == len(background) == width * height * 3
    scale = min(1, height / 480, width / 640)
    left = 53 * scale
    mid_y = height - (42 + (24 + 33 * (lines - 1)) / 2) * scale
    # The left edge is free of glyphs at every line count. Test both radii and
    # the half-opacity plateau, independently of the scene's spatial brightness.
    samples = {"outside": [], "feather": [], "plateau": [], "interior": []}
    for edge in range(math.ceil(30 * scale) + 1):
        x = math.floor(left - edge - 1 + .5)
        distance = edge + .5
        alpha = .5 * max(0, min(1, (30 * scale - distance) / (15 * scale)))
        band = "outside" if alpha == 0 else "plateau" if alpha == .5 else "feather"
        for y in range(round(mid_y - 2 * scale), round(mid_y + 2 * scale)):
            offset = (y * width + x) * 3
            before = background[offset:offset + 3]
            after = actual[offset:offset + 3]
            if min(before) < 24:
                continue  # A black background cannot establish opacity.
            samples[band].append(max(abs(a - b * (1 - alpha))
                                     for a, b in zip(after, before)))
    # Below the last glyph, still inside the full-opacity radius: check the
    # body as well as its left edge without confusing white particles with ink.
    for y in range(round(height - 35 * scale), round(height - 32 * scale)):
        for x in range(round(85 * scale), round(150 * scale)):
            offset = (y * width + x) * 3
            before = background[offset:offset + 3]
            if min(before) >= 24:
                samples["interior"].append(max(abs(a - b * .5) for a, b in
                    zip(actual[offset:offset + 3], before)))
    result = {}
    for band, errors in samples.items():
        assert len(errors) >= 2, (width, height, "insufficient message evidence", band)
        maximum = max(errors)
        assert maximum <= 1.1, (width, height, "message opacity/feather changed", band, maximum)
        result[band] = {"pixels": len(errors), "max_error_8bit": round(maximum, 3)}
    return result
