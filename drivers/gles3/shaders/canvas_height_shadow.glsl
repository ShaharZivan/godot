/* clang-format off */
#[modes]

mode_shadow =
mode_receiver = #define MODE_RECEIVER

#[specializations]

#[vertex]

// Height shadows, Compatibility renderer. Same geometry and math as the RD version
// (servers/rendering/renderer_rd/shaders/canvas_height_shadow.glsl), but both targets are
// depth textures: the depth test does the keep-the-highest blend, so no float color target
// (a WebGL2 extension) is needed.

#ifdef MODE_RECEIVER

// Receiver height buffer: an occluder's footprint, filled with its height.
layout(location = 0) in highp vec3 vertex; // x, y, height scale (occluder local space).

// Occluder local space -> clip, as the two rows of a 2x3.
uniform highp vec4 to_clip1;
uniform highp vec4 to_clip2;
uniform highp float height_px;

out highp float value_interp;

void main() {
	highp vec4 v = vec4(vertex.xy, 0.0, 1.0) * mat4(to_clip1, to_clip2, vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
	gl_Position = vec4(v.xy, 0.0, 1.0);
	value_interp = vertex.z * height_px;
}

#else

#include "../../../servers/rendering/renderer_rd/shaders/canvas_height_shadow_inc.glsl"

layout(location = 0) in highp vec4 edge; // Edge start (xy) and end (zw), occluder local space.
layout(location = 1) in highp vec4 corner; // along, up, two_sided, bottom_cap.

// Occluder local space -> light UV, as the two rows of a 2x3.
uniform highp vec4 to_light_uv1;
uniform highp vec4 to_light_uv2;
uniform highp vec2 light_uv;
// Occluder height / light height.
uniform highp float k;
// Occluder base height / light height.
uniform highp float k_base;
uniform highp float winding_sign;
// The map's rect in light UV.
uniform highp vec4 fit;
uniform highp vec2 parallel_dir;
uniform highp float parallel;

out highp float value_interp;

void main() {
	highp mat4 xf = mat4(to_light_uv1, to_light_uv2, vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
	highp vec2 a = (vec4(edge.xy, 0.0, 1.0) * xf).xy;
	highp vec2 b = (vec4(edge.zw, 0.0, 1.0) * xf).xy;
	highp float w;
	gl_Position = height_shadow_project(a, b, corner.x, corner.y, corner.z, corner.w, light_uv, k, k_base, winding_sign, parallel > 0.5, parallel_dir, fit, w);
	value_interp = w;
}

#endif

#[fragment]

in highp float value_interp;

void main() {
#ifdef MODE_RECEIVER
	// Depth test LESS keeps the tallest top over each pixel. Heights up to 4096 px.
	gl_FragDepth = clamp(1.0 - value_interp / 4096.0, 0.0, 1.0);
#else
	// Depth test LESS keeps the smallest w: the highest thing above each texel.
	gl_FragDepth = clamp(value_interp, 0.0, 1.0);
#endif
}
