// Leaf / needle cards on trees. Alpha-tested (no blending, so no sorting and no
// overdraw cost from transparency), two-sided, swaying in the wind.
// UV2.x = how much this vertex sways (0 at the trunk, 1 at branch tips).
shader_type spatial;
render_mode cull_disabled, diffuse_burley, specular_schlick_ggx;

uniform sampler2D card : source_color, filter_linear_mipmap, repeat_disable;
uniform float alpha_cut = 0.45;
uniform float wind = 0.18;
uniform vec3 tint : source_color = vec3(1.0);
uniform float translucency = 0.35;

void vertex() {
	vec3 wp = (MODEL_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz; // per-tree phase
	float s = UV2.x;
	float t = TIME;
	VERTEX.x += sin(t * 1.6 + wp.x * 0.37 + VERTEX.y * 0.6) * wind * s;
	VERTEX.z += cos(t * 1.3 + wp.z * 0.41 + VERTEX.y * 0.5) * wind * s * 0.8;
	VERTEX.y += sin(t * 2.3 + wp.x + VERTEX.x) * wind * 0.25 * s;
}

void fragment() {
	vec4 c = texture(card, UV);
	ALBEDO = c.rgb * tint * COLOR.rgb;
	// Mipmaps average the alpha towards zero, so far crowns would thin out and
	// shimmer; raise alpha with the mip level to keep the leaf coverage.
	vec2 texel = UV * vec2(textureSize(card, 0));
	vec2 dx = dFdx(texel), dy = dFdy(texel);
	float lod = max(0.0, 0.5 * log2(max(dot(dx, dx), dot(dy, dy))));
	ALPHA = c.a * (1.0 + lod * 0.22);
	ALPHA_SCISSOR_THRESHOLD = alpha_cut;
	// With MSAA on (High / Ultra) edges become alpha-to-coverage: soft, not jagged.
	ALPHA_ANTIALIASING_EDGE = 0.3;
	ALPHA_TEXTURE_COORDINATE = texel;
	ROUGHNESS = 0.75;
	SPECULAR = 0.25;
	// Leaves lit from behind glow a little (sun through the canopy).
	BACKLIGHT = c.rgb * translucency;
	// Back faces of a card use the flipped normal so both sides light the same.
	if (!FRONT_FACING) NORMAL = -NORMAL;
}
