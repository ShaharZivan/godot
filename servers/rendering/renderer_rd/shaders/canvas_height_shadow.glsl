#[vertex]

#version 450

#VERSION_DEFINES

#ifdef MODE_RECEIVER

// Receiver height buffer: an occluder's footprint, filled with its height.
layout(location = 0) in highp vec3 vertex; // x, y, height scale (occluder local space).

layout(push_constant, std430) uniform Constants {
	mat2x4 to_clip; // Occluder local space -> clip (transposed 2x3).
	float height;
	float pad0;
	float pad1;
	float pad2;
}
constants;

layout(location = 0) out highp float value_interp;

void main() {
	mat4 xf = mat4(constants.to_clip[0], constants.to_clip[1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
	gl_Position = vec4((vec4(vertex.xy, 0.0, 1.0) * xf).xy, 0.0, 1.0);
	value_interp = vertex.z * constants.height;
}

#else

#include "canvas_height_shadow_inc.glsl"

layout(location = 0) in highp vec4 edge; // Edge start (xy) and end (zw), occluder local space.
layout(location = 1) in highp vec4 corner; // along, up, two_sided, bottom_cap.

layout(push_constant, std430) uniform Constants {
	mat2x4 to_light_uv; // Occluder local space -> light UV (transposed 2x3).
	vec2 light_uv;
	float k; // Occluder height / light height.
	float winding;
	vec4 fit; // The map's rect in light UV.
	vec2 parallel_dir;
	uint parallel;
	float k_base; // Occluder base height / light height.
}
constants;

layout(location = 0) out highp float value_interp;

void main() {
	mat4 xf = mat4(constants.to_light_uv[0], constants.to_light_uv[1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
	vec2 a = (vec4(edge.xy, 0.0, 1.0) * xf).xy;
	vec2 b = (vec4(edge.zw, 0.0, 1.0) * xf).xy;
	float w;
	gl_Position = height_shadow_project(a, b, corner.x, corner.y, corner.z, corner.w, constants.light_uv, constants.k, constants.k_base, constants.winding, constants.parallel != 0u, constants.parallel_dir, constants.fit, w);
	value_interp = w;
}

#endif

#[fragment]

#version 450

#VERSION_DEFINES

layout(location = 0) in highp float value_interp;
layout(location = 0) out highp float value_out;

void main() {
	// Shadow map: blended with MIN, each texel keeps the highest thing above it.
	// Receiver buffer: blended with MAX, each pixel keeps the tallest top over it.
	value_out = value_interp;
}
