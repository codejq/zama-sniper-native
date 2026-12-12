// Grass clumps (geometry only, no texture). UV.y goes 0 at the root to 1 at the tip.
// Bends with the wind and shrinks away before its draw distance so it never pops.
shader_type spatial;
render_mode cull_disabled, diffuse_lambert_wrap, specular_disabled;

uniform vec3 root_color : source_color = vec3(0.10, 0.16, 0.05);
uniform vec3 tip_color : source_color = vec3(0.48, 0.58, 0.24);
uniform float wind = 0.25;
uniform float fade_start = 20.0;
uniform float fade_end = 40.0;

varying float tip;

void vertex() {
	vec3 origin = (MODEL_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
	float d = length(origin - CAMERA_POSITION_WORLD);
	float shrink = 1.0 - smoothstep(fade_start, fade_end, d);
	tip = UV.y;
	VERTEX *= vec3(1.0, shrink, 1.0);
	float bend = UV.y * UV.y;
	float t = TIME;
	VERTEX.x += sin(t * 2.1 + origin.x * 0.35 + origin.z * 0.2) * wind * bend;
	VERTEX.z += cos(t * 1.7 + origin.z * 0.3) * wind * 0.7 * bend;
	// Point normals up so blades are lit like the ground (no dark backsides).
	NORMAL = normalize(mix(NORMAL, vec3(0.0, 1.0, 0.0), 0.75));
}

void fragment() {
	ALBEDO = mix(root_color, tip_color, tip) * COLOR.rgb;
	ROUGHNESS = 0.85;
	BACKLIGHT = vec3(0.12, 0.16, 0.05) * tip;
}
