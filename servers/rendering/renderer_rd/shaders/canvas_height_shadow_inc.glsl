// Height shadows: the renderer-independent math.
//
// Kept free of Vulkan-only syntax (no sets/bindings, no separate samplers) so the
// Compatibility (GLES3) port can reuse it as-is.
//
// The height shadow map of a light covers part of the light's texture square
// ("light UV", 0..1): the fit rect, just big enough for the shadows actually
// cast. It is rendered as if seen by a camera at the light, Light::height pixels
// above the floor, looking straight down. Seen from there the floor maps linearly
// onto light UV, and a point z pixels above the floor at floor position p lands at
//     light_uv + (p - light_uv) / w,    w = 1 - z / H
// i.e. the similar-triangles stretch of a classic shadow projection. The map stores,
// per texel, the smallest w of anything on the light ray down to that floor point
// (1.0 = nothing): the highest point that ray passes over, i.e. what it hits first.

// One vertex of an occluder's height shadow geometry (see
// RendererCanvasRender::build_height_shadow_geometry), already in light UV.
//   a, b          the edge, wound so the occluder's inside is on the left
//   along, up     corner of the edge quad (along the edge 0/1, height fraction)
//   two_sided     1 for open polylines: always cast, never drop the quad
//   bottom_cap    1 for the footprint triangles: drawn at the base, only when lifted
//   k             occluder height / light height, clamped below 1
//   k_base        occluder base_height / light height (<= k): where it starts
//   winding       sign of the occluder-to-light-UV transform's determinant
//   parallel      cast away from the light at constant width (see parallel_dir)
//   parallel_dir  occluder centre - light, in light UV: the direction and stretch
//                 a parallel cast uses for every point
//   fit           the map's rect in light UV (position, size)
// Returns the clip position; r_w receives w for the fragment shader.
vec4 height_shadow_project(vec2 a, vec2 b, float along, float up, float two_sided, float bottom_cap, vec2 light_uv, float k, float k_base, float winding, bool parallel, vec2 parallel_dir, vec4 fit, out float r_w) {
	if (bottom_cap > 0.5 && k_base <= 0.0) {
		// Standing on the floor: the footprint is under the occluder itself. Degenerate, nothing drawn.
		r_w = 1.0;
		return vec4(0.0, 0.0, 0.0, 1.0);
	}
	vec2 e = b - a;
	vec2 outward = vec2(e.y, -e.x) * winding;
	// Edges facing the light cast nothing beyond the occluder itself, and keeping them
	// would shade the occluder's own top: collapse their quad onto the floor edge.
	vec2 toward_light = parallel ? -parallel_dir : light_uv - a;
	bool faces_light = dot(outward, toward_light) > 0.0;
	// z as a fraction of the light's height. The bottom sits at the base; a floating occluder's
	// shadow then only covers what its base-to-top slab hides, loose from its footprint.
	float z = (two_sided > 0.5 || !faces_light) && up > 0.0 ? max(up * k, k_base) : k_base;
	vec2 p = mix(a, b, along);
	float w = 1.0 - z;
	r_w = w;
	if (parallel) {
		// Every point moves as the occluder's centre would: a straight band.
		vec2 q = p + parallel_dir * (1.0 / w - 1.0);
		return vec4(2.0 * (q - fit.xy) / fit.zw - 1.0, 0.0, 1.0);
	}
	// ndc = 2 * ((light_uv + (p - light_uv) / w) - fit.xy) / fit.zw - 1, written pre-divide so the
	// GPU's perspective divide does the stretch and interpolation stays correct.
	return vec4((2.0 * (light_uv - fit.xy) / fit.zw - 1.0) * w + 2.0 * (p - light_uv) / fit.zw, 0.0, w);
}

// Where the light ray to a receiver at height r above floor point uv meets the floor
// (where to look it up in the map). r_over_h = r / H.
vec2 height_shadow_lookup_uv(vec2 uv, vec2 light_uv, float r_over_h) {
	return light_uv + (uv - light_uv) / (1.0 - r_over_h);
}

// The largest stored w that still lets the light reach a receiver r pixels up:
// anything on its ray higher than r (plus a half pixel of bias) is in the way.
float height_shadow_threshold(float r, float inv_light_height) {
	return 1.0 - (r + 0.5) * inv_light_height;
}

// 1.0 if a stored map value shadows the receiver.
float height_shadow_test(float stored_w, float threshold) {
	return stored_w < threshold ? 1.0 : 0.0;
}
