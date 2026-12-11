// SPDX-License-Identifier: MIT
shader_type spatial;
render_mode diffuse_burley;
uniform int terrain_kind = 9;
uniform float motion_strength = 1.0;
uniform float animation_time = 0.0;
uniform bool mobile = false;
uniform int quality_tier = 2;
uniform sampler2D mobile_grain : filter_linear, repeat_enable;
varying vec3 world_position;
varying vec3 world_normal;

float hash_value(vec2 p) {
	return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}
float grain(vec2 p) {
	if (mobile) {
		return texture(mobile_grain, p / 32.0).r;
	}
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
	world_normal = normalize(MODEL_NORMAL_MATRIX * NORMAL);
}
void fragment() {
	vec2 p = world_position.xz;
	float footprint = max(length(dFdx(p)), length(dFdy(p)));
	float broad = grain(p * 1.4);
	float detail = grain(p * 19.0);
	float fine_weight = 1.0 - smoothstep(0.27, 0.66, footprint * 73.0);
	float fine = !mobile && fine_weight > 0.001 ? mix(0.5, grain(p * 73.0), fine_weight) : 0.5;
	// Baked diorama contact AO in COLOR.a (cliff bases, canopies, structures).
	float contact_ao = clamp(COLOR.a, 0.58, 1.0);
	vec3 colour = COLOR.rgb * (0.84 + broad * 0.19 + detail * 0.14 + fine * 0.055) * contact_ao;
	// Subtle drifting world-space cloud shadows on Desktop High/Medium for living HD-2D atmosphere.
	if (!mobile && quality_tier >= 1 && motion_strength > 0.01) {
		float cloud = grain(p * 0.14 + vec2(animation_time * 0.045, animation_time * 0.022));
		colour *= mix(0.93, 1.04, smoothstep(0.32, 0.72, cloud));
	}
	if (terrain_kind == 2 || terrain_kind == 9) {
		colour += vec3(0.065, 0.035, -0.035) * (broad - 0.5)
			+ vec3(-0.025, 0.035, 0.025) * (detail - 0.5);
	}
	float shore = 1.0 - smoothstep(0.02, 0.30 + broad * 0.075, UV2.y);
	vec2 slope = vec2(0.0);
	if (terrain_kind == 0) {
		float t = animation_time * motion_strength;
		float a = p.x * 11.5 + p.y * 4.8 + t * 0.68;
		float b = p.y * 16.5 - p.x * 3.2 - t * 0.52;
		float wave = sin(a) * sin(b);
		float wave2 = sin(p.x * 7.2 - p.y * 9.4 + t * 0.42);
		slope = vec2(
			11.5 * cos(a) * sin(b) + 7.2 * cos(p.x * 7.2 - p.y * 9.4 + t * 0.42) * 0.45,
			4.8 * cos(a) * sin(b) + 16.5 * sin(a) * cos(b)
		) * 0.022;
		// Beer-Lambert depth absorption: translucent teal-amber shallows -> deep indigo center.
		vec3 deep_water = colour * vec3(0.62, 0.78, 1.06);
		vec3 shallow_water = colour * vec3(1.18, 1.24, 0.96) + vec3(0.022, 0.038, 0.028);
		colour = mix(deep_water, shallow_water, shore * 0.84);
		colour *= 0.92 + (wave * 0.055 + wave2 * 0.035);
		if (quality_tier >= 1) {
			// Analytical Fresnel sky gradient + sun sparkle glint.
			float ndotv = clamp(dot(normalize(NORMAL), normalize(VIEW)), 0.0, 1.0);
			float fresnel = pow(1.0 - ndotv, 3.0);
			vec3 sky_refl = vec3(0.42, 0.58, 0.74);
			colour = mix(colour, sky_refl, fresnel * 0.34);
			float glint = pow(max(0.0, wave * 0.7 + wave2 * 0.3), 8.0);
			colour += vec3(0.22, 0.28, 0.26) * glint;
			// Dual surging shoreline foam ribbons + dual-scrolling shallow caustics.
			float foam_edge = UV2.y + (broad - 0.5) * 0.036;
			float foam1 = 1.0 - smoothstep(0.014, 0.054, abs(foam_edge - 0.062 - 0.024 * sin(t * 1.65 + detail * 2.2)));
			float foam2 = (1.0 - smoothstep(0.012, 0.044, abs(foam_edge - 0.135 - 0.018 * cos(t * 1.25 - broad * 3.0)))) * 0.52;
			float c1 = sin(p.x * 16.0 + sin(p.y * 7.5 + t * 0.9)) * cos(p.y * 17.5 - sin(p.x * 7.5 - t * 0.7));
			float c2 = sin((p.x - p.y) * 12.0 - t * 0.85) * cos((p.x + p.y) * 13.0 + t * 0.65);
			float caustic = pow(max(0.0, c1 * 0.65 + c2 * 0.45), 3.6);
			colour += vec3(0.24, 0.34, 0.33) * (foam1 * 0.78 + foam2) + vec3(0.11, 0.19, 0.16) * caustic * shore;
		} else {
			// Budget Low-tier Android fast shoreline foam only (skips Fresnel + dual caustics).
			float foam1 = 1.0 - smoothstep(0.016, 0.058, abs(UV2.y - 0.068));
			colour += vec3(0.20, 0.28, 0.28) * foam1 * 0.72;
		}
		ROUGHNESS = mix(0.16, 0.06, 0.5 + wave * 0.5);
		SPECULAR = 0.78;
	} else {
		if (terrain_kind == 12 || terrain_kind == 8) {
			float rows = terrain_kind == 12 ? 1.55 : 1.25;
			vec2 stone = fract(vec2(p.x * rows + mod(floor(p.y * rows), 2.0) * 0.5, p.y * rows));
			float edge = min(min(stone.x, 1.0 - stone.x), min(stone.y, 1.0 - stone.y));
			float aa = clamp(footprint * rows * 0.6, 0.005, 0.11);
			float mortar = (1.0 - smoothstep(0.022 - aa, 0.045 + aa, edge)) *
				(1.0 - smoothstep(0.045, 0.12, footprint * rows));
			colour *= 1.0 - 0.30 * mortar;
			slope = (stone - 0.5) * (1.0 - mortar) * 0.38;
		} else if (terrain_kind == 10) {
			float ridge = p.x * 24.0 + grain(p * 2.0) * 0.35;
			float row = sin(ridge);
			colour *= 0.87 + row * 0.13 * (1.0 - smoothstep(0.4, 1.5, footprint * 24.0));
			slope.x = cos(ridge) * 0.22;
		} else if (terrain_kind == 4 || terrain_kind == 5) {
			float ripple = p.x * 14.0 + grain(p * 0.7) * 7.0;
			colour *= 0.96 + sin(ripple) * 0.035;
			slope.x = cos(ripple) * 0.13;
		} else if (terrain_kind == 1) {
			colour *= 0.93 + grain(p * 3.0) * 0.11 -
				0.12 * road_track(UV - vec2(0.5), int(round(UV2.x)), footprint, broad);
		}
		colour *= mix(vec3(1.0), vec3(0.76, 0.79, 0.80), shore * 0.63);
		// World-space triplanar stratified cliff rock + mossy upper overhang lip.
		float slope_band = 1.0 - smoothstep(0.62, 0.86, world_normal.y);
		if (slope_band > 0.01) {
			float cliff_u = abs(world_normal.x) > abs(world_normal.z) ? world_position.z : world_position.x;
			float strata = grain(vec2(cliff_u * 4.5, world_position.y * 16.0 + broad * 1.4));
			float crack = quality_tier >= 1 ? grain(vec2(cliff_u * 14.0, world_position.y * 28.0)) : 0.5;
			vec3 rock_col = vec3(0.38, 0.36, 0.34) * (0.72 + strata * 0.38 + crack * 0.16);
			float moss_lip = smoothstep(0.58, 0.82, world_normal.y) * smoothstep(0.35, 0.75, broad);
			colour = mix(colour, mix(rock_col, colour * 0.88, moss_lip), slope_band * 0.82);
		}
		ROUGHNESS = mix(terrain_kind == 6 ? 0.65 : 0.94, 0.53, shore * 0.64);
		SPECULAR = 0.25;
	}
	NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(slope.x, 0.0, slope.y, 0.0)).xyz);
	ALBEDO = colour;
}
