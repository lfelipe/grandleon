// SPDX-License-Identifier: MIT
shader_type spatial;
render_mode depth_draw_never, cull_disabled;

uniform vec4 tint : source_color;

void fragment() {
	vec2 p = abs(UV - vec2(0.5));
	float wear = sin(UV.x * 53.0 + UV.y * 19.0) * 0.024 +
		sin(UV.y * 61.0 - UV.x * 27.0) * 0.014;
	float edge = max(p.x, p.y) + wear;
	float opacity = 1.0 - smoothstep(0.27, 0.49, edge);
	ALBEDO = tint.rgb * (0.87 + abs(wear) * 5.0);
	ALPHA = tint.a * opacity;
	ROUGHNESS = 0.98;
	SPECULAR = 0.05;
}
