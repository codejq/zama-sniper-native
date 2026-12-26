// People (CC0 Quaternius base bodies) dressed by body region, like the browser game:
// shirt, trousers, shoes, gloves and a head covering are painted over the sculpted
// body using the vertex's rest-pose position (baked into CUSTOM0 when the model is
// loaded, see humans.cpp), so clothes stay put while the body animates.
// Soldiers' faces are covered (a balaclava with an eye slit); civilians show their
// face, with hair painted over the scalp.
// arms_only keeps just the arms: used for the first-person view model.
shader_type spatial;
render_mode blend_mix, cull_back, diffuse_burley, specular_schlick_ggx;

uniform sampler2D albedo_tex : source_color, filter_linear_mipmap_anisotropic;
uniform sampler2D normal_tex : hint_normal, filter_linear_mipmap_anisotropic;
uniform bool has_normal = false;
// Woven cloth (Poly Haven "rough_linen"): the weave on every clothed part.
uniform sampler2D cloth_albedo : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D cloth_normal : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform bool has_cloth = false;
uniform float cloth_scale = 9.0;
uniform vec3 shirt : source_color = vec3(0.4);
uniform vec3 pants : source_color = vec3(0.2);
uniform vec3 shoes : source_color = vec3(0.1);
uniform vec3 gloves : source_color = vec3(0.08);
uniform bool gloves_on = false;
uniform vec3 wrap_a : source_color = vec3(0.92);          // head cover
uniform vec3 wrap_b : source_color = vec3(0.65, 0.08, 0.08); // its pattern
uniform bool wrap_checked = false;                        // shemagh-style check
uniform bool head_cover = true;
uniform vec3 hair : source_color = vec3(0.12, 0.08, 0.05);
uniform bool long_hair = false;
uniform bool camo_on = false;
uniform vec3 camo_a : source_color = vec3(0.25, 0.28, 0.18);
uniform vec3 camo_b : source_color = vec3(0.35, 0.32, 0.22);
uniform vec3 camo_c : source_color = vec3(0.12, 0.13, 0.1);
uniform float skin = 1.0;
uniform vec3 skin_tint = vec3(1.0);   // per channel, on top of `skin` (the sniper's fair skin)
uniform float sleeve_end = 0.67;   // |x| where sleeves end (0.67 long, 0.4 short)
uniform float pants_end = 0.1;     // height where trousers end (0.1 long, 0.5 shorts)
uniform float body_scale = 1.0;    // 1.81 m / this body's height
uniform bool arms_only = false;
uniform float puff = 0.024;        // clothes stand this far off the skin (hides the muscles)

varying vec3 rest;

float hash3(vec3 p) { return fract(sin(dot(p, vec3(12.9898, 78.233, 37.719))) * 43758.5453); }
float noise3(vec3 p) {
	vec3 i = floor(p);
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(hash3(i), hash3(i + vec3(1, 0, 0)), f.x), mix(hash3(i + vec3(0, 1, 0)), hash3(i + vec3(1, 1, 0)), f.x), f.y),
			mix(mix(hash3(i + vec3(0, 0, 1)), hash3(i + vec3(1, 0, 1)), f.x), mix(hash3(i + vec3(0, 1, 1)), hash3(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}

void vertex() {
	rest = CUSTOM0.xyz * body_scale;
	// Loose cloth: push clothed areas out along the normal (not hands, feet or face).
	float ax = abs(rest.x);
	bool arm = ax > 0.24 && rest.y > 1.28;
	bool covered = arm ? ax < sleeve_end : (rest.y > 0.12 && rest.y < 1.47);
	if (covered && !arms_only) {
		VERTEX += NORMAL * puff;
	}
}

void fragment() {
	vec3 r = rest;
	float ax = abs(r.x);
	bool arm = ax > 0.24 && r.y > 1.28;
	if (arms_only && !(ax > 0.205 && r.y > 1.22)) {
		discard;
	}
	vec3 base = texture(albedo_tex, UV).rgb;
	float shade = 0.86 + 0.18 * dot(base, vec3(0.299, 0.587, 0.114));
	vec3 col = base * skin * skin_tint;
	// 0 skin, 1 shirt, 2 trousers, 3 shoes, 4 gloves, 5 head cover, 6 hair
	int part = 0;
	bool head = !arm && r.y >= 1.49 && !(r.y < 1.58 && ax > 0.085);

	if (arm) {
		if (ax < sleeve_end) { part = 1; }
		else if (ax > 0.66 && gloves_on) { part = 4; }
	} else if (!head && r.y >= 0.95) {
		part = 1;
	} else if (r.y < 0.95) {
		if (r.y < 0.11) { part = 3; }
		else if (r.y > pants_end) { part = 2; }
	}
	if (head && head_cover) {
		// Covered head and face; only a narrow slit is left for the eyes.
		bool slit = r.z > 0.02 && r.y > 1.676 && r.y < 1.722 && ax < 0.072;
		if (!slit) { part = 5; }
	} else if (head || (long_hair && !arm && r.y > 1.38 && r.z < -0.02 && ax < 0.11)) {
		// Hairline: high on the forehead, down past the ears at the sides and to the
		// nape at the back (to the shoulders for long hair).
		float back = smoothstep(0.05, -0.05, r.z);
		float side = smoothstep(0.045, 0.075, ax);
		float line = 1.752 - 0.05 * side - (long_hair ? 0.34 : 0.13) * back;
		line += 0.006 * sin(r.x * 90.0);
		if (r.y > line) { part = 6; }
	}
	if (part == 1) { col = shirt; }
	else if (part == 2) { col = r.y > 0.9 ? pants * 0.55 : pants; }
	else if (part == 3) { col = shoes; }
	else if (part == 4) { col = gloves; }
	else if (part == 5) {
		col = wrap_a;
		if (wrap_checked) {
			float lx = step(0.82, fract((r.x * 0.7 + r.z) * 26.0));
			float ly = step(0.82, fract(r.y * 26.0));
			col = mix(wrap_a, wrap_b, max(lx, ly));
		}
		// Cloth folds around the face.
		col *= 0.88 + 0.24 * noise3(r * vec3(18.0, 40.0, 18.0));
	}
	if (part == 6) {
		// Strands: streaks running down the head.
		float strands = noise3(r * vec3(70.0, 9.0, 70.0));
		col = hair * (0.75 + 0.5 * strands);
	}
	if (camo_on && (part == 1 || part == 2)) {
		// Woodland-style blotches: two warped layers with crisp edges, the dark one
		// smaller and broken up, over the base colour.
		vec3 w = r * 6.5 + vec3(noise3(r * 3.1), noise3(r * 3.1 + 7.3), noise3(r * 3.1 + 13.7)) * 1.6;
		float big = noise3(w) * 0.7 + noise3(w * 2.3) * 0.3;
		float small = noise3(w * 2.1 + 5.0) * 0.65 + noise3(w * 5.0) * 0.35;
		col = camo_a;
		if (big > 0.54) { col = camo_b; }
		if (small > 0.6) { col = camo_c; }
	}
	bool clothed = part != 0;
	float weave = 1.0;
	if (has_cloth && clothed && part != 6) {
		// The cloth's own light and dark threads, and soft folds round the joints.
		weave = 0.65 + 0.35 * texture(cloth_albedo, UV * cloth_scale).r / 0.8;
		float folds = noise3(r * vec3(7.0, 34.0, 7.0));
		weave *= 0.9 + 0.16 * folds;
	}
	ALBEDO = min(clothed ? col * shade * weave : col, vec3(0.92));
	ROUGHNESS = part == 6 ? 0.7 : (clothed ? 0.92 : 0.55);
	SPECULAR = clothed ? 0.25 : 0.45;
	if (has_cloth && clothed && part != 6) {
		// Fabric hides the sculpted muscle detail and shows its weave instead.
		NORMAL_MAP = texture(cloth_normal, UV * cloth_scale).rgb;
		NORMAL_MAP_DEPTH = 0.8;
	} else if (has_normal) {
		NORMAL_MAP = texture(normal_tex, UV).rgb;
		NORMAL_MAP_DEPTH = clothed ? 0.0 : 1.0;
	}
}
