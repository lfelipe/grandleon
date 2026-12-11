// SPDX-License-Identifier: MIT
shader_type spatial;
render_mode cull_disabled, diffuse_lambert;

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
uniform float dissolve_amount : hint_range(0.0, 1.0) = 0.0;
uniform bool rim_lighting = true;

const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);

vec3 to_srgb(vec3 linear_rgb) {
	return pow(max(linear_rgb, vec3(0.0)), vec3(1.0 / 2.2));
}

vec3 to_linear(vec3 srgb_rgb) {
	return pow(max(srgb_rgb, vec3(0.0)), vec3(2.2));
}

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
	float dissolve_edge = 0.0;
	if (dissolve_amount > 0.001) {
		float noise_v = fract(sin(dot(floor(UV * 64.0), vec2(127.1, 311.7))) * 43758.5453);
		float threshold = dissolve_amount * 1.12;
		if (noise_v < threshold) {
			discard;
		}
		dissolve_edge = 1.0 - smoothstep(0.0, 0.14, noise_v - threshold);
	}
	vec3 colour = source.rgb;
	if (tinted) {
		ivec2 mask_size = textureSize(team_mask, 0);
		ivec2 mask_texel = clamp(ivec2(UV * vec2(mask_size)), ivec2(0), mask_size - 1);
		vec4 mask = pixel_art ? texelFetch(team_mask, mask_texel, 0) : texture(team_mask, UV);
		// Match sprite_tint.cpp byte-space luminance curve in sRGB, then return to linear.
		vec3 src_srgb = to_srgb(source.rgb);
		vec3 fac_srgb = faction;
		float brightness = dot(src_srgb, LUMA);
		float middle = dot(fac_srgb, LUMA);
		vec3 dye_srgb = brightness <= middle
			? fac_srgb * (brightness / max(middle, 0.0001))
			: mix(fac_srgb, vec3(1.0), (brightness - middle) / max(1.0 - middle, 0.0001));
		float mask_weight = alpha_mask ? mask.a : dot(mask.rgb, LUMA);
		colour = mix(colour, to_linear(dye_srgb), mask_weight);
	}
	if (acted) {
		colour = mix(colour, vec3(dot(colour, LUMA)), 0.65) * vec3(0.56, 0.63, 0.72);
	}
	float top_edge = 0.0;
	float opp_edge = 0.0;
	if (rim_lighting) {
		float row_top = size.y >= 256 ? floor(UV.y * 2.0) * 0.5 + 0.001 : 0.0;
		vec2 texel_step = vec2(2.0 / float(size.x), 2.0 / float(size.y));
		vec2 rim_uv = vec2(max(0.0, UV.x - texel_step.x), max(UV.y - texel_step.y, row_top));
		vec2 opp_uv = vec2(min(1.0, UV.x + texel_step.x), min(1.0, UV.y + texel_step.y));
		top_edge = max(0.0, source.a - texture(sheet, rim_uv).a);
		opp_edge = max(0.0, source.a - texture(sheet, opp_uv).a);
		// Crisp subtle silhouette separation + procedural sun-aligned bevel normal.
		if (pixel_art && (top_edge > 0.35 || opp_edge > 0.35)) {
			colour *= 0.84;
		}
	}
	vec3 ember_glow = vec3(1.0, 0.56, 0.18) * dissolve_edge * 2.2;
	ALBEDO = mix(colour, flash_colour, flash_amount);
	EMISSION = vec3(1.0, 0.88, 0.68) * top_edge * 0.11 + vec3(0.45, 0.62, 0.86) * opp_edge * 0.04 + flash_colour * flash_amount * 0.72 + ember_glow;
	ROUGHNESS = 0.90;
	SPECULAR = 0.10;
	NORMAL = normalize(vec3((opp_edge - top_edge) * 0.28, 0.24 + top_edge * 0.14, 0.94));
}
