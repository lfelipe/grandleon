// SPDX-License-Identifier: MIT
shader_type spatial;
render_mode unshaded, depth_draw_never, cull_disabled;
uniform vec4 tint : source_color;
uniform int borders = 0;
uniform int glyph = 0;
void fragment() {
	float distance_to_edge = 1.0;
	if ((borders & 1) != 0) { distance_to_edge = min(distance_to_edge, UV.y); }
	if ((borders & 2) != 0) { distance_to_edge = min(distance_to_edge, 1.0 - UV.x); }
	if ((borders & 4) != 0) { distance_to_edge = min(distance_to_edge, 1.0 - UV.y); }
	if ((borders & 8) != 0) { distance_to_edge = min(distance_to_edge, UV.x); }
	float border = 1.0 - smoothstep(0.025, 0.058, distance_to_edge);
	vec2 p = abs(UV - vec2(0.5));
	float mark = 0.0;
	if (glyph == 1) {
		mark = (1.0 - smoothstep(0.028, 0.052, abs(p.x - 0.22 - p.y * 0.52))) *
			(1.0 - smoothstep(0.17, 0.19, p.y));
	} else if (glyph == 2) {
		mark = (1.0 - smoothstep(0.043, 0.070, min(p.x, p.y))) *
			(1.0 - smoothstep(0.20, 0.23, max(p.x, p.y)));
	} else if (glyph == 3) {
		vec2 q = abs(UV - vec2(0.5, 0.46)) / vec2(0.28, 0.16);
		float rim = abs(length(q) - 1.0);
		float tail = abs(UV.x - (0.48 - (UV.y - 0.61) * 0.66));
		mark = max(1.0 - smoothstep(0.10, 0.23, rim),
			(1.0 - smoothstep(0.030, 0.053, tail)) * step(0.60, UV.y) * (1.0 - step(0.76, UV.y)));
	} else if (glyph == 4) {
		mark = 1.0 - smoothstep(0.025, 0.052, abs(p.x + p.y - 0.22));
	}
	ALBEDO = tint.rgb;
	ALPHA = mix(tint.a, 0.9, max(border, mark));
}
