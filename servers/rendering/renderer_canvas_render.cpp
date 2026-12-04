/**************************************************************************/
/*  renderer_canvas_render.cpp                                            */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "renderer_canvas_render.h"

#include "core/math/geometry_2d.h"

#include "servers/rendering/rendering_server_globals.h"

RendererCanvasRender *RendererCanvasRender::singleton = nullptr;

const Rect2 &RendererCanvasRender::Item::get_rect() const {
	if (custom_rect || (!rect_dirty && !update_when_visible && skeleton == RID())) {
		return rect;
	}

	//must update rect

	if (commands == nullptr) {
		rect = Rect2();
		rect_dirty = false;
		return rect;
	}

	Transform2D xf;
	bool found_xform = false;
	bool first = true;

	const Item::Command *c = commands;

	while (c) {
		Rect2 r;

		switch (c->type) {
			case Item::Command::TYPE_RECT: {
				const Item::CommandRect *crect = static_cast<const Item::CommandRect *>(c);
				r = crect->rect;

			} break;
			case Item::Command::TYPE_NINEPATCH: {
				const Item::CommandNinePatch *style = static_cast<const Item::CommandNinePatch *>(c);
				r = style->rect;
			} break;

			case Item::Command::TYPE_POLYGON: {
				const Item::CommandPolygon *polygon = static_cast<const Item::CommandPolygon *>(c);
				r = polygon->polygon.rect_cache;
			} break;
			case Item::Command::TYPE_PRIMITIVE: {
				const Item::CommandPrimitive *primitive = static_cast<const Item::CommandPrimitive *>(c);
				for (uint32_t j = 0; j < primitive->point_count; j++) {
					if (j == 0) {
						r.position = primitive->points[0];
					} else {
						r.expand_to(primitive->points[j]);
					}
				}
			} break;
			case Item::Command::TYPE_MESH: {
				const Item::CommandMesh *mesh = static_cast<const Item::CommandMesh *>(c);
				AABB aabb = RSG::mesh_storage->mesh_get_aabb(mesh->mesh, skeleton);

				r = Rect2(aabb.position.x, aabb.position.y, aabb.size.x, aabb.size.y);

			} break;
			case Item::Command::TYPE_MULTIMESH: {
				const Item::CommandMultiMesh *multimesh = static_cast<const Item::CommandMultiMesh *>(c);
				AABB aabb = RSG::mesh_storage->multimesh_get_aabb(multimesh->multimesh);

				r = Rect2(aabb.position.x, aabb.position.y, aabb.size.x, aabb.size.y);

			} break;
			case Item::Command::TYPE_PARTICLES: {
				const Item::CommandParticles *particles_cmd = static_cast<const Item::CommandParticles *>(c);
				if (particles_cmd->particles.is_valid()) {
					AABB aabb = RSG::particles_storage->particles_get_aabb(particles_cmd->particles);
					r = Rect2(aabb.position.x, aabb.position.y, aabb.size.x, aabb.size.y);
				}

			} break;
			case Item::Command::TYPE_TRANSFORM: {
				const Item::CommandTransform *transform = static_cast<const Item::CommandTransform *>(c);
				xf = transform->xform;
				found_xform = true;
				[[fallthrough]];
			}
			default: {
				c = c->next;
				continue;
			}
		}

		if (found_xform) {
			r = xf.xform(r);
		}

		if (first) {
			rect = r;
			first = false;
		} else {
			rect = rect.merge(r);
		}
		c = c->next;
	}

	rect_dirty = false;
	return rect;
}

RendererCanvasRender::Item::CommandMesh::~CommandMesh() {
	if (mesh_instance.is_valid()) {
		RSG::mesh_storage->mesh_instance_free(mesh_instance);
	}
}

void RendererCanvasRender::build_height_shadow_geometry(const Vector<Vector2> &p_points, bool p_closed, const Vector<float> &p_heights, LocalVector<float> &r_vertices, LocalVector<uint32_t> &r_indices, LocalVector<float> &r_cap_vertices, LocalVector<uint32_t> &r_cap_indices) {
	r_vertices.clear();
	r_indices.clear();
	r_cap_vertices.clear();
	r_cap_indices.clear();

	LocalVector<Vector2> pts;
	LocalVector<float> hs;
	for (int i = 0; i < p_points.size(); i++) {
		const float h = i < p_heights.size() ? CLAMP(p_heights[i], 0.0f, 1.0f) : 1.0f;
		if (!pts.is_empty() && pts[pts.size() - 1].is_equal_approx(p_points[i])) {
			hs[hs.size() - 1] = MAX(hs[hs.size() - 1], h);
			continue;
		}
		pts.push_back(p_points[i]);
		hs.push_back(h);
	}
	if (p_closed && pts.size() > 1 && pts[0].is_equal_approx(pts[pts.size() - 1])) {
		hs[0] = MAX(hs[0], hs[hs.size() - 1]);
		pts.resize(pts.size() - 1);
		hs.resize(hs.size() - 1);
	}
	if (pts.size() < 2) {
		return;
	}

	bool reversed = false;
	if (p_closed) {
		// Signed area: wind counter-clockwise (inside on the left of each edge).
		real_t area = 0;
		for (uint32_t i = 0; i < pts.size(); i++) {
			const Vector2 &a = pts[i];
			const Vector2 &b = pts[(i + 1) % pts.size()];
			area += a.x * b.y - b.x * a.y;
		}
		reversed = area < 0;
	}

	const uint32_t edge_count = p_closed ? pts.size() : pts.size() - 1;
	const float two_sided = p_closed ? 0.0 : 1.0;
	for (uint32_t i = 0; i < edge_count; i++) {
		const uint32_t j = (i + 1) % pts.size();
		Vector2 a = pts[i];
		Vector2 b = pts[j];
		float ha = hs[i];
		float hb = hs[j];
		if (reversed) {
			SWAP(a, b);
			SWAP(ha, hb);
		}
		const uint32_t base = r_vertices.size() / HEIGHT_SHADOW_VERTEX_FLOATS;
		// (along, up): bottom a, bottom b, top b, top a.
		const float corners[4][2] = { { 0, 0 }, { 1, 0 }, { 1, hb }, { 0, ha } };
		for (int c = 0; c < 4; c++) {
			r_vertices.push_back(a.x);
			r_vertices.push_back(a.y);
			r_vertices.push_back(b.x);
			r_vertices.push_back(b.y);
			r_vertices.push_back(corners[c][0]);
			r_vertices.push_back(corners[c][1]);
			r_vertices.push_back(two_sided);
			r_vertices.push_back(0.0);
		}
		r_indices.push_back(base + 0);
		r_indices.push_back(base + 1);
		r_indices.push_back(base + 2);
		r_indices.push_back(base + 2);
		r_indices.push_back(base + 3);
		r_indices.push_back(base + 0);
	}

	if (p_closed && pts.size() >= 3) {
		Vector<Vector2> poly;
		for (const Vector2 &p : pts) {
			poly.push_back(p);
		}
		const Vector<int> tris = Geometry2D::triangulate_polygon(poly);
		if (!tris.is_empty()) {
			for (uint32_t i = 0; i < pts.size(); i++) {
				r_cap_vertices.push_back(pts[i].x);
				r_cap_vertices.push_back(pts[i].y);
				r_cap_vertices.push_back(hs[i]);
			}
			for (int t : tris) {
				r_cap_indices.push_back(t);
			}
			// The same footprint in the shadow stream, as the bottom cap (see the header).
			const uint32_t base = r_vertices.size() / HEIGHT_SHADOW_VERTEX_FLOATS;
			for (uint32_t i = 0; i < pts.size(); i++) {
				const float v[HEIGHT_SHADOW_VERTEX_FLOATS] = { (float)pts[i].x, (float)pts[i].y, (float)pts[i].x, (float)pts[i].y, 0.0, 0.0, 1.0, 1.0 };
				for (float f : v) {
					r_vertices.push_back(f);
				}
			}
			for (int t : tris) {
				r_indices.push_back(base + t);
			}
		}
	}
}

bool RendererCanvasRender::compute_height_shadow_fit(const Light *p_light, const LocalVector<LightOccluderInstance *> &p_casters, int p_tile_size, Rect2 &r_fit, Transform2D &r_to_light_uv, Vector2 &r_light_uv) {
	r_to_light_uv = p_light->light_shader_xform.affine_inverse();
	r_light_uv = r_to_light_uv.xform(p_light->xform_cache.get_origin());

	bool has_fit = false;
	for (const LightOccluderInstance *instance : p_casters) {
		const Transform2D xf = r_to_light_uv * instance->xform_cache;
		const float k = MIN(instance->height / p_light->height, 0.98f);
		const Vector2 centre = xf.xform(instance->aabb_cache.get_center());
		const Rect2 &r = instance->aabb_cache;
		const Vector2 r_end = r.get_end();
		const Vector2 corners[4] = { r.position, Vector2(r_end.x, r.position.y), r_end, Vector2(r.position.x, r_end.y) };
		for (const Vector2 &corner : corners) {
			const Vector2 p = xf.xform(corner);
			const Vector2 top = instance->parallel_shadow ? p + (centre - r_light_uv) * (1.0 / (1.0 - k) - 1.0) : r_light_uv + (p - r_light_uv) / (1.0 - k);
			if (!has_fit) {
				r_fit = Rect2(p, Vector2());
				has_fit = true;
			}
			r_fit.expand_to(p);
			r_fit.expand_to(top);
		}
	}
	if (!has_fit) {
		return false;
	}
	r_fit = r_fit.intersection(Rect2(0, 0, 1, 1));
	if (r_fit.size.x <= 0.0 || r_fit.size.y <= 0.0) {
		return false;
	}
	// A stable map: the side is rounded up to quarter-octave steps and the corner snapped to the map's own
	// texel grid. Fitted exactly, the map slid under the shadows whenever the casters' bounds shifted a
	// little (a unit turning to aim), and every shadow of the light shimmered. Now the grid only moves when
	// the bounds cross a size step.
	const real_t need = MAX(MAX(r_fit.size.x, r_fit.size.y), 0.02) * 1.04;
	const real_t side = Math::pow((real_t)2.0, Math::ceil(Math::log(need) / Math::log((real_t)2.0) * 4) / 4);
	const real_t texel = side / MAX(p_tile_size, 1);
	Vector2 corner = r_fit.get_center() - Vector2(side, side) * 0.5;
	corner = (corner / texel).floor() * texel;
	r_fit = Rect2(corner, Vector2(side, side));
	return true;
}
