// SPDX-License-Identifier: MIT
shader_type spatial;
render_mode diffuse_burley;
uniform int terrain_kind = 9;
uniform float motion_strength = 1.0;
uniform float animation_time = 0.0;
varying vec3 world_position;

float hash_value(vec2 p) {
	return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}
float grain(vec2 p) {
	vec2 cell = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash_value(cell), hash_value(cell + vec2(1, 0)), f.x),
		mix(hash_value(cell + vec2(0, 1)), hash_value(cell + vec2(1, 1)), f.x), f.y);
}
float road_track(vec2 local, int connections, float footprint, float irregularity) {
	float stripe = 0.0;
	float width = clamp(footprint, 0.015, 0.13);
	bool junction = connections == 7 || connections == 11 || connections == 13 ||
		connections == 14 || connections == 15;
	for (int i = 0; i < 4; i++) {
		if ((connections & (1 << i)) == 0) { continue; }
		bool vertical = (i & 1) == 0;
		float along = vertical ? local.y : local.x;
		float across = vertical ? local.x : local.y;
		float direction = (i == 0 || i == 3) ? -1.0 : 1.0;
		float arm = junction ? smoothstep(0.12, 0.38, direction * along) :
			smoothstep(-0.10, 0.06, direction * along);
		float centre = 0.145 + irregularity * 0.022;
		stripe = max(stripe, arm * (1.0 - smoothstep(0.016, 0.016 + width, abs(abs(across) - centre))));
	}
	return stripe * (1.0 - smoothstep(0.055, 0.13, footprint));
}
void vertex() {
	world_position = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}
void fragment() {
	vec2 p = world_position.xz;
	float footprint = max(length(dFdx(p)), length(dFdy(p)));
	float broad = grain(p * 1.4);
	float detail = grain(p * 19.0);
	float fine_weight = 1.0 - smoothstep(0.27, 0.66, footprint * 73.0);
	float fine = fine_weight > 0.001 ? mix(0.5, grain(p * 73.0), fine_weight) : 0.5;
	vec3 colour = COLOR.rgb * (0.83 + broad * 0.20 + detail * 0.14 + fine * 0.055);
	float shore = 1.0 - smoothstep(0.025, 0.26 + broad * 0.065, UV2.y);
	if (terrain_kind == 0) {
		float t = animation_time * motion_strength;
		float wave = sin(p.x * 12.0 + p.y * 5.0 + t * 0.6) * sin(p.y * 17.0 - t * 0.48);
		colour *= 0.92 + wave * 0.07;
		colour += vec3(0.05, 0.08, 0.09) * pow(max(0.0, wave), 10.0);
		colour = mix(colour, colour * vec3(1.13, 1.17, 0.90) + vec3(0.015, 0.024, 0.01), shore * 0.73);
		ROUGHNESS = 0.26;
		SPECULAR = 0.65;
	} else {
		if (terrain_kind == 12 || terrain_kind == 8) {
			float rows = terrain_kind == 12 ? 1.55 : 1.25;
			vec2 stone = fract(vec2(p.x * rows + mod(floor(p.y * rows), 2.0) * 0.5, p.y * rows));
			float edge = min(min(stone.x, 1.0 - stone.x), min(stone.y, 1.0 - stone.y));
			float aa = clamp(footprint * rows * 0.6, 0.005, 0.11);
			float mortar = (1.0 - smoothstep(0.022 - aa, 0.045 + aa, edge)) *
				(1.0 - smoothstep(0.045, 0.12, footprint * rows));
			colour *= 1.0 - 0.30 * mortar;
		} else if (terrain_kind == 10) {
			float row = sin(p.x * 24.0 + grain(p * 2.0) * 0.35);
			colour *= 0.87 + row * 0.13 * (1.0 - smoothstep(0.4, 1.5, footprint * 24.0));
		} else if (terrain_kind == 4 || terrain_kind == 5) {
			colour *= 0.96 + sin(p.x * 14.0 + grain(p * 0.7) * 7.0) * 0.035;
		} else if (terrain_kind == 1) {
			colour *= 0.93 + grain(p * 3.0) * 0.11 -
				0.12 * road_track(UV - vec2(0.5), int(round(UV2.x)), footprint, broad);
		}
		colour *= mix(vec3(1.0), vec3(0.76, 0.79, 0.80), shore * 0.63);
		ROUGHNESS = terrain_kind == 6 ? 0.65 : 0.94;
		SPECULAR = 0.25;
	}
	ALBEDO = colour;
}
