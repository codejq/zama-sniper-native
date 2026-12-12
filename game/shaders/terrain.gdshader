// Terrain: blends four photo-scanned ground materials (grass, rock, dirt, sand).
// Blend weights come from the mesh vertex colours (r=grass, g=rock, b=dirt, a=sand),
// computed on the CPU from slope, height and distance to the lake.
// Anti-tiling: each texture is sampled at two scales and mixed by distance.
shader_type spatial;
render_mode blend_mix, cull_back, diffuse_burley, specular_schlick_ggx;

uniform sampler2D grass_albedo : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D grass_normal : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D rock_albedo : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D rock_normal : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D dirt_albedo : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D dirt_normal : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D sand_albedo : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D sand_normal : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;

uniform float tile = 0.22;            // repeats per metre (near)
uniform float far_tile = 0.035;       // repeats per metre (far, breaks up repetition)
uniform float far_blend_start = 25.0;
uniform float far_blend_end = 140.0;
uniform bool high_detail = true;      // off on Low: one scale, no normal maps
uniform vec3 grass_tint : source_color = vec3(0.68, 0.9, 0.5);
uniform vec3 rock_tint : source_color = vec3(1.0);
uniform vec3 dirt_tint : source_color = vec3(1.0);
uniform vec3 sand_tint : source_color = vec3(1.0);
// Snow settles on flat ground and thins out on slopes and low down by the water.
uniform float snow_amount = 0.0;

varying vec3 wpos;
varying float wup;

void vertex() {
	wpos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	wup = NORMAL.y;
}

vec4 layer(sampler2D tex, vec2 uv_near, vec2 uv_far, float far_t) {
	vec4 a = texture(tex, uv_near);
	if (!high_detail) return a;
	vec4 b = texture(tex, uv_far);
	return mix(a, mix(a, b, 0.55), far_t);
}

void fragment() {
	vec4 w = COLOR;
	w /= max(w.r + w.g + w.b + w.a, 0.0001);
	float dist = length(wpos - CAMERA_POSITION_WORLD);
	float far_t = smoothstep(far_blend_start, far_blend_end, dist);
	vec2 uv = wpos.xz * tile;
	// Rotated far UVs so the two scales never line up.
	vec2 uvf = mat2(vec2(0.8, -0.6), vec2(0.6, 0.8)) * wpos.xz * far_tile;

	vec3 alb = vec3(0.0);
	alb += layer(grass_albedo, uv, uvf, far_t).rgb * grass_tint * w.r;
	alb += layer(rock_albedo, uv * 0.6, uvf, far_t).rgb * rock_tint * w.g;
	alb += layer(dirt_albedo, uv, uvf, far_t).rgb * dirt_tint * w.b;
	alb += layer(sand_albedo, uv, uvf, far_t).rgb * sand_tint * w.a;

	// Large-scale brightness variation, sampled from the grass texture at a tiny scale.
	float macro = texture(grass_albedo, wpos.xz * 0.004).g;
	alb *= mix(0.82, 1.12, macro);
	float snow = 0.0;
	if (snow_amount > 0.0) {
		// Patchy edge from the rock texture so the snow line is not a smooth band.
		float grain = texture(rock_albedo, uv * 0.35).r;
		snow = smoothstep(0.72, 0.9, wup + grain * 0.25 - (1.0 - snow_amount) * 0.4) * smoothstep(-2.0, 1.5, wpos.y);
		alb = mix(alb, vec3(0.86, 0.9, 0.95) * mix(0.92, 1.05, grain), snow);
	}
	ALBEDO = alb;
	ROUGHNESS = mix(0.92, 0.6, snow);
	SPECULAR = mix(0.3, 0.45, snow);

	if (high_detail) {
		vec3 n = vec3(0.0);
		n += texture(grass_normal, uv).rgb * w.r;
		n += texture(rock_normal, uv * 0.6).rgb * w.g;
		n += texture(dirt_normal, uv).rgb * w.b;
		n += texture(sand_normal, uv).rgb * w.a;
		NORMAL_MAP = n;
		NORMAL_MAP_DEPTH = mix(1.0, 0.3, far_t);
	}
}
