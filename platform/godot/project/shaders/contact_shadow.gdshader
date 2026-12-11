// SPDX-License-Identifier: MIT
shader_type spatial;
render_mode unshaded, shadows_disabled, cull_disabled, depth_draw_never;

uniform vec4 tint : source_color = vec4(0.01, 0.02, 0.025, 0.46);
uniform float ring = 0.0;

void fragment() {
	float radius = length(UV * 2.0 - 1.0);
	float shadow = 1.0 - smoothstep(0.18, 1.0, radius);
	float halo = smoothstep(0.66, 0.76, radius) * (1.0 - smoothstep(0.83, 0.98, radius));
	ALBEDO = tint.rgb;
	ALPHA = tint.a * mix(shadow, halo, ring);
}
