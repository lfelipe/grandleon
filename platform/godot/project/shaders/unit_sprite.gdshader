// SPDX-License-Identifier: MIT
shader_type spatial;
render_mode cull_disabled, diffuse_lambert_wrap;

uniform sampler2D sheet : source_color, filter_linear_mipmap_anisotropic;
uniform sampler2D team_mask : filter_linear_mipmap_anisotropic;
uniform vec3 faction = vec3(1.0);
uniform bool tinted = false;
uniform bool alpha_mask = false;
uniform bool pixel_art = false;
uniform bool acted = false;
uniform vec3 flash_colour : source_color = vec3(1.0);
uniform float flash_amount = 0.0;
uniform float visibility = 1.0;

const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);

void vertex() {
	vec3 scale = vec3(length(MODEL_MATRIX[0].xyz), length(MODEL_MATRIX[1].xyz),
		length(MODEL_MATRIX[2].xyz));
	MODELVIEW_MATRIX = VIEW_MATRIX * mat4(
		vec4(INV_VIEW_MATRIX[0].xyz * scale.x, 0.0),
		vec4(INV_VIEW_MATRIX[1].xyz * scale.y, 0.0),
		vec4(INV_VIEW_MATRIX[2].xyz * scale.z, 0.0), MODEL_MATRIX[3]);
	MODELVIEW_NORMAL_MATRIX = mat3(1.0);
}

void fragment() {
	ivec2 size = textureSize(sheet, 0);
	ivec2 texel = clamp(ivec2(UV * vec2(size)), ivec2(0), size - 1);
	vec4 source = pixel_art ? texelFetch(sheet, texel, 0) : texture(sheet, UV);
	if (source.a < 0.45) {
		discard;
	}
	// Dither partial room reveals so the cutouts keep an opaque depth and
	// shadow pass. Use window coordinates to keep the pattern pixel-sized.
	if (visibility < 1.0 && fract(dot(floor(FRAGCOORD.xy), vec2(0.5, 0.25))) >= visibility) {
		discard;
	}
	vec3 colour = source.rgb;
	if (tinted) {
		vec4 mask = pixel_art ? texelFetch(team_mask, texel, 0) : texture(team_mask, UV);
		float brightness = dot(source.rgb, LUMA);
		float middle = dot(faction, LUMA);
		vec3 dye = brightness <= middle
			? faction * (brightness / max(middle, 0.0001))
			: mix(faction, vec3(1.0), (brightness - middle) / max(1.0 - middle, 0.0001));
		colour = mix(colour, dye, alpha_mask ? mask.a : dot(mask.rgb, LUMA));
	}
	if (acted) {
		colour = mix(colour, vec3(dot(colour, LUMA)), 0.62) * vec3(0.60, 0.67, 0.76);
	}
	float top_edge = max(0.0, source.a - texture(sheet, UV - vec2(0.0, 2.0 / float(size.y))).a);
	ALBEDO = mix(colour, flash_colour, flash_amount);
	EMISSION = colour * 0.10 + vec3(1.0, 0.82, 0.58) * top_edge * 0.12
		+ flash_colour * flash_amount * 0.42;
	ROUGHNESS = 0.88;
	NORMAL = normalize(vec3(0.0, 0.55, 1.0));
}
