"""Shared authored road footprint, in Blender XY metres (engine X,-Z)."""
import math


HALF_WIDTH = 3.5
SHOULDER = .8


def center(x):
    return 10.5 + 2.8 * math.tanh(x / 45)


def clearance(x, y):
    """Positive outside the conservative road/turn-in planting exclusion."""
    lane = abs(y - center(x)) - HALF_WIDTH - SHOULDER
    # Includes the flared entrance; the actual asphalt stops before the islands.
    entrance = max(abs(x + 16) - 7, 9 - y, y - 18.8)
    return min(lane, entrance)


def box_clear(low, high, margin=.5):
    x, y = (low[0]+high[0])/2, (low[1]+high[1])/2
    radius = math.hypot(high[0]-low[0], high[1]-low[1])/2
    return clearance(x, y) > radius + margin
