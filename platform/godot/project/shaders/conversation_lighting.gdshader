// SPDX-License-Identifier: MIT
shader_type canvas_item;
render_mode unshaded;

uniform vec3 ambient;
uniform vec3 warm;
uniform vec2 focus;
uniform vec2 radius;

void fragment() {
	vec2 local = (UV - focus) / radius;
	float light = max(0.0, 1.0 - dot(local, local));
	vec4 source = texture(TEXTURE, UV);
	COLOR = vec4(source.rgb * mix(ambient, warm, light * light), source.a);
}
