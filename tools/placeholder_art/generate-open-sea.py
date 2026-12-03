#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Generate the shared open-sea story backdrop."""

from math import exp, log1p, sin
from pathlib import Path
from random import Random

from PIL import Image, ImageDraw


WIDTH, HEIGHT = 576, 324
# Keep open water visible above the compact console dialogue panel.
HORIZON = 98
LIGHT_X = 0.57
OUTPUT = (Path(__file__).resolve().parents[2]
          / "platform/godot/project/art/story/open_sea.png")


def clamp(value):
    return max(0.0, min(1.0, value))


def mix(base, light, amount):
    return tuple(round(a + (b - a) * amount) for a, b in zip(base, light))


def noise_field(random, width, height):
    layers = []
    for columns, rows in ((6, 5), (15, 10), (34, 17), (79, 36)):
        image = Image.new("L", (columns, rows))
        image.putdata([random.randrange(256) for _ in range(columns * rows)])
        layers.append(image.resize((width, height), Image.Resampling.BICUBIC).load())
    return layers


def draw_sky(image, random):
    first, second, detail, grain = noise_field(random, WIDTH, HORIZON)
    for y in range(HORIZON):
        height = y / HORIZON
        base = mix((31, 52, 78), (121, 158, 167), height ** 0.8)
        for x in range(WIDTH):
            horizontal = x / WIDTH - LIGHT_X
            glow = exp(-(horizontal / 0.27) ** 2 - ((height - 0.84) / 0.31) ** 2)
            sky = mix(base, (250, 193, 128), glow * 0.82)
            density = (first[x, y] * 0.46 + second[x, y] * 0.34
                       + detail[x, y] * 0.15 + grain[x, y] * 0.05) / 255
            cloud = clamp((density - 0.47 + sin(height * 24.0) * 0.05) * 5.5)
            cloud *= 1.0 - clamp(glow - 0.3) * 0.7
            dark = mix((39, 55, 78), (86, 116, 141), height)
            tint = mix(dark, (219, 143, 108), glow * 0.44)
            sky = mix(sky, tint, cloud)
            haze = max(0.0, 1.0 - abs(height - 0.976) * 25)
            image.putpixel((x, y), mix(sky, (226, 185, 144), haze * (0.1 + glow * 0.35)))


def draw_water(image, random):
    for y in range(HORIZON, HEIGHT):
        depth = (y - HORIZON) / (HEIGHT - HORIZON)
        base = mix((81, 137, 153), (15, 53, 75), depth ** 0.66)
        phase = 37 * log1p(depth * 14)
        for x in range(WIDTH):
            horizontal = x / WIDTH - LIGHT_X
            swept = phase + horizontal * (7 + 22 * depth) + 1.3 * sin(horizontal * 13 - depth * 3)
            crest = max(0.0, sin(swept)) ** 3
            end = 0.45 + 0.55 * abs(sin(horizontal * 20 + 3.1 * sin(y * 0.17)))
            reflection = exp(-(horizontal / (0.13 + depth * 0.10)) ** 2) * (1 - depth * 0.68)
            trough = max(0.0, -sin(swept + 0.6)) * 0.19
            water = mix(base, (13, 44, 64), trough)
            sheen = mix((133, 188, 188), (238, 184, 113), reflection)
            image.putpixel((x, y), mix(water, sheen, crest * end * (0.34 + 0.37 * reflection)))

    detail = ImageDraw.Draw(image)
    for _ in range(225):
        y = random.randrange(HORIZON + 2, HEIGHT)
        x = random.randrange(WIDTH)
        depth = (y - HORIZON) / (HEIGHT - HORIZON)
        length = random.randint(2, 4 + round(depth * 16))
        light = exp(-((x / WIDTH - LIGHT_X) / (0.13 + depth * 0.10)) ** 2)
        color = mix(image.getpixel((x, y)), mix((147, 181, 195), (245, 194, 128), light), 0.32)
        detail.line((x, y, min(x + length, WIDTH - 1), y), fill=color)


def main():
    image = Image.new("RGB", (WIDTH, HEIGHT))
    random = Random(431)
    draw_sky(image, random)
    draw_water(image, random)
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    image.save(OUTPUT, optimize=True)


if __name__ == "__main__":
    main()
