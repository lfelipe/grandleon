// SPDX-License-Identifier: MIT
shader_type spatial;
render_mode diffuse_lambert, world_vertex_coords;

uniform vec3 tree_colour : source_color;
uniform sampler2D grain : source_color, filter_linear_mipmap, repeat_enable;
uniform float animation_time = 0.0;
uniform float motion_strength = 1.0;

void vertex() {
	float wave = sin(animation_time * 1.5 + VERTEX.x * 0.35 + VERTEX.z * 0.29);
	float sway = wave * 0.028 * motion_strength * smoothstep(0.28, 1.10, VERTEX.y);
	VERTEX.xz += vec2(sway, sway * 0.42);
}

void fragment() {
	ALBEDO = tree_colour * texture(grain, UV).rgb;
	ROUGHNESS = 0.94;
}
