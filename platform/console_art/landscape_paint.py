"""Baked lighting for console ground, plants, and settlement models."""

# Terrain kind order is shared by the console stage exporters.
GROUND_COVER = (0, 0, 4, 3, 0, 0, 1, 1, 2, 0, 0, 3, 0)
GROUND_SHADE = (195, 218, 245)
GROUND_SUN = (286, 273, 250)
CUTOUT_BASE = (198, 218, 235)


def ground_tint(kinds: tuple[int, int, int, int]) -> tuple[int, int, int]:
    """Use the same colour at every mesh corner shared by adjacent tiles."""
    cover = sum(GROUND_COVER[kind] for kind in kinds)
    return tuple((sun * (16 - cover) + shade * cover + 8) // 16
                 for shade, sun in zip(GROUND_SHADE, GROUND_SUN))


def raised_tint(height: float) -> tuple[int, int, int]:
    """Cool the base of a rock or plant and warm its exposed upper surfaces."""
    sun = max(0.0, min(1.0, height))
    return tuple(round(low + (high - low) * sun)
                 for low, high in zip((186, 211, 239), (311, 287, 251)))


def shade_model(kind: str, point: tuple[float, float, float], colour: tuple[int, int, int]) -> tuple[int, int, int]:
    """Keep the beacon flames and generic visibility covers in their own palette."""
    light = model_tint(kind, point)
    return tuple(min(255, (value * tint + 128) // 256) for value, tint in zip(colour, light))


def model_tint(kind: str, point: tuple[float, float, float]) -> tuple[int, int, int]:
    if kind.startswith("signal_beacon_") or kind == "visual_cover":
        return (256, 256, 256)
    x, y, z = point
    return raised_tint(y / 1.35 - x * 0.075 - z * 0.035)
