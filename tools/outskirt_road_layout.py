"""Outdoor authoring frame, in Blender XY metres (engine X,-Z)."""
import math


# Unreal Desert Road pivot, converted from centimetres. Local X runs along
# the road and positive Y faces the station. Keep the long desert approach.
ORIGIN = (-13.5, 3.5)
ANGLE = math.radians(-98)
C, S = math.cos(ANGLE), math.sin(ANGLE)
HALF_WIDTH = 4.55
SHOULDER = .8
COURT = (-18, 10, 3, 22)


def world(x, y):
    return ORIGIN[0]+C*x-S*y, ORIGIN[1]+S*x+C*y


def local(x, y):
    x, y = x-ORIGIN[0], y-ORIGIN[1]
    return C*x+S*y, -S*x+C*y


def clearance(x, y):
    """Positive outside the road and compacted forecourt."""
    u, v = local(x, y)
    left, right, bottom, top = COURT
    return min(abs(v)-HALF_WIDTH-SHOULDER, max(left-u, u-right, bottom-v, v-top))


def box_clear(low, high, margin=.5):
    x, y = (low[0]+high[0])/2, (low[1]+high[1])/2
    radius = math.hypot(high[0]-low[0], high[1]-low[1])/2
    return clearance(x, y) > radius + margin
