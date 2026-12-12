// SPDX-License-Identifier: MIT
// Subtle HD-2D miniature diorama focal blur (top/bottom 12% only; 0% on active playfield)
// paired with a gentle warm edge vignette.
shader_type canvas_item;

uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_linear_mipmap;
uniform float blur_strength : hint_range(0.0, 3.0) = 1.35;
uniform float vignette_strength : hint_range(0.0, 0.4) = 0.14;

void fragment() {
	vec2 uv = SCREEN_UV;
	float top_band = smoothstep(0.14, 0.0, uv.y);
	float bot_band = smoothstep(0.88, 1.0, uv.y);
	float blur_mask = max(top_band, bot_band);
	vec3 col;
	if (blur_mask > 0.001 && blur_strength > 0.001) {
		vec2 px = SCREEN_PIXEL_SIZE * (1.25 + blur_mask * blur_strength * 2.4);
		// 9-tap circular disc bokeh kernel with gentle highlight bloom weighting.
		vec3 acc = texture(screen_texture, uv).rgb * 0.20;
		float wsum = 0.20;
		const vec2 TAPS[8] = vec2[](
			vec2(1.0, 0.0), vec2(-1.0, 0.0), vec2(0.0, 1.0), vec2(0.0, -1.0),
			vec2(0.707, 0.707), vec2(-0.707, 0.707), vec2(0.707, -0.707), vec2(-0.707, -0.707)
		);
		for (int i = 0; i < 8; i++) {
			vec3 s = texture(screen_texture, uv + TAPS[i] * px).rgb;
			float luma = dot(s, vec3(0.299, 0.587, 0.114));
			float w = 0.10 * (1.0 + smoothstep(0.65, 1.0, luma) * 0.45);
			acc += s * w;
			wsum += w;
		}
		col = acc / wsum;
	} else {
		col = texture(screen_texture, uv).rgb;
	}
	vec2 centered = (uv - vec2(0.5)) * vec2(1.0, 0.92);
	float vig = smoothstep(0.42, 0.88, length(centered));
	col *= mix(vec3(1.0), vec3(0.86, 0.84, 0.80), vig * vignette_strength);
	COLOR = vec4(col, 1.0);
}
