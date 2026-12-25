#pragma once

#include "Res/cgltf.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <limits>
#include <memory>
#include <vector>

// Geometry only. A mesh's glTF default material is not evidence for a Niagara override.
namespace VfxSource {
struct Vertex { float position[3], uv[2]; };
struct Geometry {
	std::vector<Vertex> vertices;
	std::vector<unsigned int> indices;
	std::array<float, 3> lo{}, hi{};
};

// Bounded static, single-instance, single-material, embedded-buffer glTF 2 profile.
// No normalization or centering: glTF is measured in meters, and the authored pivot matters.
inline bool DecodeIndexedGlb(const std::string& path, Geometry& output) {
	output = {};
	std::error_code ec;
	const auto bytes = std::filesystem::file_size(path, ec);
	if (ec || bytes < 28 || bytes > 8u * 1024u * 1024u) return false;
	cgltf_options options{};
	cgltf_data* raw = nullptr;
	if (cgltf_parse_file(&options, path.c_str(), &raw) != cgltf_result_success) return false;
	std::unique_ptr<cgltf_data, decltype(&cgltf_free)> data(raw, cgltf_free);
	if (raw->file_type != cgltf_file_type_glb || raw->buffers_count != 1 || raw->buffers[0].uri ||
		!raw->bin || raw->buffers[0].size > raw->bin_size || raw->meshes_count != 1 ||
		raw->nodes_count != 1 || raw->nodes[0].mesh != raw->meshes || raw->nodes[0].skin ||
		raw->nodes[0].parent || raw->nodes[0].children_count || raw->animations_count || raw->skins_count ||
		raw->meshes[0].primitives_count != 1 || raw->extensions_required_count != 0) return false;
	if (cgltf_load_buffers(&options, raw, path.c_str()) != cgltf_result_success ||
		cgltf_validate(raw) != cgltf_result_success) return false;
	const cgltf_primitive& prim = raw->meshes[0].primitives[0];
	const auto* pos = cgltf_find_accessor(&prim, cgltf_attribute_type_position, 0);
	const auto* uv = cgltf_find_accessor(&prim, cgltf_attribute_type_texcoord, 0);
	const auto* idx = prim.indices;
	if (prim.type != cgltf_primitive_type_triangles || prim.targets_count || prim.has_draco_mesh_compression ||
		!pos || !uv || !idx || !pos->buffer_view || !uv->buffer_view || !idx->buffer_view ||
		pos->is_sparse || uv->is_sparse || idx->is_sparse || pos->type != cgltf_type_vec3 ||
		pos->component_type != cgltf_component_type_r_32f || uv->type != cgltf_type_vec2 ||
		idx->type != cgltf_type_scalar || (idx->component_type != cgltf_component_type_r_8u &&
		idx->component_type != cgltf_component_type_r_16u && idx->component_type != cgltf_component_type_r_32u) ||
		pos->count == 0 || pos->count > 65536 || pos->count != uv->count || idx->count == 0 ||
		idx->count > 196608 || idx->count % 3) return false;
	Geometry mesh;
	mesh.vertices.reserve(pos->count);
	mesh.indices.reserve(idx->count);
	mesh.lo.fill((std::numeric_limits<float>::max)());
	mesh.hi.fill((std::numeric_limits<float>::lowest)());
	float m[16]{};
	cgltf_node_transform_world(&raw->nodes[0], m);
	for (size_t i = 0; i < pos->count; ++i) {
		Vertex v{}; float p[3]{};
		if (!cgltf_accessor_read_float(pos, i, p, 3) || !cgltf_accessor_read_float(uv, i, v.uv, 2) ||
			!std::isfinite(v.uv[0]) || !std::isfinite(v.uv[1])) return false;
		for (size_t axis = 0; axis < 3; ++axis) {
			const float n = p[0]*m[axis] + p[1]*m[4+axis] + p[2]*m[8+axis] + m[12+axis];
			if (!std::isfinite(n)) return false;
			v.position[axis] = n;
			mesh.lo[axis] = (std::min)(mesh.lo[axis], n);
			mesh.hi[axis] = (std::max)(mesh.hi[axis], n);
		}
		mesh.vertices.push_back(v);
	}
	for (size_t i = 0; i < idx->count; ++i) {
		const size_t index = cgltf_accessor_read_index(idx, i);
		if (index >= mesh.vertices.size()) return false;
		mesh.indices.push_back(static_cast<unsigned int>(index));
	}
	output = std::move(mesh);
	return true;
}
}
