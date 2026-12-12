// Lake: two scrolling normal maps, depth-tinted colour, sky reflections from the
// environment. Opaque (no transparency pass), so it is cheap on phones.
shader_type spatial;
render_mode cull_back, diffuse_burley, specular_schlick_ggx;

uniform sampler2D ripples : hint_normal, filter_linear_mipmap, repeat_enable;
uniform vec3 deep : source_color = vec3(0.05, 0.16, 0.2);
uniform vec3 shallow : source_color = vec3(0.18, 0.32, 0.3);
uniform float scale = 0.06;
uniform float speed = 0.02;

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
	ALBEDO = mix(shallow, deep, 0.6 + 0.4 * fres);
	METALLIC = 0.0;
	ROUGHNESS = 0.04;
	SPECULAR = 0.7;
}
