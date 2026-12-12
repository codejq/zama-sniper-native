// Lake: two scrolling normal maps, depth-tinted colour, sky reflections from the
// environment. Opaque (no transparency pass), so it is cheap on phones.
shader_type spatial;
render_mode cull_back, diffuse_burley, specular_schlick_ggx;

uniform sampler2D ripples : hint_normal, filter_linear_mipmap, repeat_enable;
uniform vec3 deep : source_color = vec3(0.05, 0.16, 0.2);
uniform vec3 shallow : source_color = vec3(0.18, 0.32, 0.3);
uniform float scale = 0.06;
uniform float speed = 0.02;
uniform bool lava = false;   // molten rock: slow, glowing, rough

varying vec3 wpos;

void vertex() {
	wpos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

void fragment() {
	vec2 uv = wpos.xz * scale;
	vec3 n1 = texture(ripples, uv + vec2(TIME * speed, TIME * speed * 0.6)).rgb;
	vec3 n2 = texture(ripples, uv * 1.7 - vec2(TIME * speed * 0.7, -TIME * speed * 0.4)).rgb;
	NORMAL_MAP = normalize(n1 + n2 - 1.0) * 0.5 + 0.5;
	NORMAL_MAP_DEPTH = 0.6;
	float fres = pow(1.0 - clamp(dot(NORMAL, VIEW), 0.0, 1.0), 4.0);
	if (lava) {
		float crust = texture(ripples, uv * 0.6 + vec2(TIME * 0.004)).r;
		float hot = smoothstep(0.45, 0.62, crust + sin(TIME * 0.7 + wpos.x * 0.08) * 0.04);
		ALBEDO = mix(vec3(0.08, 0.04, 0.03), vec3(0.6, 0.15, 0.02), hot);
		EMISSION = mix(vec3(0.25, 0.04, 0.0), vec3(2.6, 0.75, 0.12), hot);
		ROUGHNESS = 0.85;
		SPECULAR = 0.2;
		NORMAL_MAP_DEPTH = 0.2;
	} else {
		ALBEDO = mix(shallow, deep, 0.6 + 0.4 * fres);
		ROUGHNESS = 0.04;
		SPECULAR = 0.7;
	}
	METALLIC = 0.0;
}
