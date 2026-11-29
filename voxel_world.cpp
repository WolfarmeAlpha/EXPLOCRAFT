#include "voxel_world.h"
#include "worldgen.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/concave_polygon_shape3d.hpp>
#include <godot_cpp/classes/fast_noise_lite.hpp>
#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <algorithm>
#include <cmath>

// The generator in worldgen.h uses its own copy of the block ids. They must match.
static_assert((int)wg::GRASS == (int)VoxelWorld::GRASS &&
		(int)wg::DIRT == (int)VoxelWorld::DIRT &&
		(int)wg::STONE == (int)VoxelWorld::STONE &&
		(int)wg::SAND == (int)VoxelWorld::SAND &&
		(int)wg::LEAVES == (int)VoxelWorld::LEAVES &&
		(int)wg::WATER == (int)VoxelWorld::WATER &&
		(int)wg::TRUNK == (int)VoxelWorld::TRUNK &&
		(int)wg::COAL_ORE == (int)VoxelWorld::COAL_ORE &&
		(int)wg::IRON_ORE == (int)VoxelWorld::IRON_ORE &&
		(int)wg::SNOW == (int)VoxelWorld::SNOW &&
		(int)wg::SANDSTONE == (int)VoxelWorld::SANDSTONE &&
		(int)wg::MUD == (int)VoxelWorld::MUD &&
		(int)wg::LIMESTONE == (int)VoxelWorld::LIMESTONE &&
		(int)wg::LAVA == (int)VoxelWorld::LAVA &&
		(int)wg::GRAVEL == (int)VoxelWorld::GRAVEL,
		"worldgen.h block ids must match VoxelWorld::Block");

void VoxelWorld::_bind_methods() {}

// Terrain look: the vertex color is the block color, its alpha is the baked corner shadow (ambient occlusion).
// Soft grain is computed from the WORLD position, so blocks of the same material join with no visible grid.
static const char *TERRAIN_SHADER = R"(
shader_type spatial;
render_mode specular_disabled;

varying vec3 wpos;

float hash13(vec3 p) {
	p = fract(p * 0.3183099 + vec3(0.71, 0.113, 0.419));
	p *= 17.0;
	return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float vnoise(vec3 x) {
	vec3 i = floor(x);
	vec3 f = fract(x);
	f = f * f * (3.0 - 2.0 * f);
	float a = mix(mix(hash13(i + vec3(0.0, 0.0, 0.0)), hash13(i + vec3(1.0, 0.0, 0.0)), f.x),
			mix(hash13(i + vec3(0.0, 1.0, 0.0)), hash13(i + vec3(1.0, 1.0, 0.0)), f.x), f.y);
	float b = mix(mix(hash13(i + vec3(0.0, 0.0, 1.0)), hash13(i + vec3(1.0, 0.0, 1.0)), f.x),
			mix(hash13(i + vec3(0.0, 1.0, 1.0)), hash13(i + vec3(1.0, 1.0, 1.0)), f.x), f.y);
	return mix(a, b, f.z);
}

void vertex() {
	wpos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

void fragment() {
	float n = vnoise(wpos * 1.7) * 0.55 + vnoise(wpos * 5.3) * 0.30 + vnoise(wpos * 17.0) * 0.15;
	float grain = 0.90 + 0.20 * n;
	float ao = pow(clamp(COLOR.a, 0.0, 1.0), 1.4);
	ALBEDO = COLOR.rgb * grain * ao;
	ROUGHNESS = 0.95;
}
)";

// Water look: deeper blue seen from above, lighter and more shiny at grazing angles, gentle moving waves.
static const char *WATER_SHADER = R"(
shader_type spatial;
render_mode blend_mix, cull_disabled, depth_draw_opaque;

varying vec3 wpos;

void vertex() {
	wpos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

void fragment() {
	float t = TIME;
	vec2 p = wpos.xz;
	vec3 wave = normalize(vec3(
			-(cos(p.x * 1.7 + t * 1.3) * 0.05 + cos((p.x + p.y) * 3.1 + t * 1.9) * 0.025),
			1.0,
			-(cos(p.y * 2.1 - t * 1.1) * 0.05 + cos((p.x - p.y) * 2.7 - t * 1.5) * 0.025)));
	vec3 wn = (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz;
	float up = step(0.9, abs(wn.y));
	vec3 wave_view = normalize((VIEW_MATRIX * vec4(wave, 0.0)).xyz);
	vec3 nrm = normalize(mix(NORMAL, wave_view, up));
	NORMAL = nrm;
	float f = pow(1.0 - clamp(dot(nrm, VIEW), 0.0, 1.0), 3.0);
	vec3 deep = vec3(0.03, 0.20, 0.40);
	vec3 shallow = vec3(0.14, 0.50, 0.66);
	ALBEDO = mix(deep, shallow, 0.25 + 0.75 * f);
	ALPHA = clamp(0.58 + 0.34 * f, 0.0, 0.93);
	ROUGHNESS = 0.05;
	SPECULAR = 0.9;
}
)";

// Lava look: glowing orange with slow dark crusts that drift. It gives its own light (EMISSION).
static const char *LAVA_SHADER = R"(
shader_type spatial;
render_mode cull_disabled;

varying vec3 wpos;

float hash13(vec3 p) {
	p = fract(p * 0.3183099 + vec3(0.71, 0.113, 0.419));
	p *= 17.0;
	return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float vnoise(vec3 x) {
	vec3 i = floor(x);
	vec3 f = fract(x);
	f = f * f * (3.0 - 2.0 * f);
	float a = mix(mix(hash13(i + vec3(0.0, 0.0, 0.0)), hash13(i + vec3(1.0, 0.0, 0.0)), f.x),
			mix(hash13(i + vec3(0.0, 1.0, 0.0)), hash13(i + vec3(1.0, 1.0, 0.0)), f.x), f.y);
	float b = mix(mix(hash13(i + vec3(0.0, 0.0, 1.0)), hash13(i + vec3(1.0, 0.0, 1.0)), f.x),
			mix(hash13(i + vec3(0.0, 1.0, 1.0)), hash13(i + vec3(1.0, 1.0, 1.0)), f.x), f.y);
	return mix(a, b, f.z);
}

void vertex() {
	wpos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

void fragment() {
	float t = TIME * 0.12;
	float n = vnoise(vec3(wpos.x * 0.8 + t, wpos.y * 0.8, wpos.z * 0.8 - t)) * 0.6 + vnoise(vec3(wpos.x * 2.3 - t * 2.0, wpos.y * 2.3, wpos.z * 2.3 + t)) * 0.4;
	float heat = smoothstep(0.30, 0.70, n);
	vec3 crust = vec3(0.30, 0.04, 0.01);
	vec3 hot = vec3(1.0, 0.50, 0.06);
	vec3 c = mix(crust, hot, heat);
	ALBEDO = c * 0.5;
	EMISSION = c * (0.8 + 1.4 * heat);
	ROUGHNESS = 0.9;
}
)";


Color VoxelWorld::block_color(uint8_t b) {
	switch (b) {
		case GRASS: return Color(0.36f, 0.62f, 0.25f);
		case DIRT: return Color(0.48f, 0.34f, 0.22f);
		case STONE: return Color(0.50f, 0.50f, 0.53f);
		case SAND: return Color(0.85f, 0.79f, 0.53f);
		case WOOD: return Color(0.76f, 0.58f, 0.34f);
		case LEAVES: return Color(0.20f, 0.48f, 0.18f);
		case TRUNK: return Color(0.36f, 0.24f, 0.12f);
		case LOG: return Color(0.45f, 0.30f, 0.15f);
		case COAL_ORE: return Color(0.12f, 0.12f, 0.14f);
		case IRON_ORE: return Color(0.78f, 0.58f, 0.46f);
		case TABLE: return Color(0.62f, 0.40f, 0.16f);
		case FURNACE: return Color(0.33f, 0.33f, 0.37f);
		case SNOW: return Color(0.93f, 0.95f, 0.98f);
		case SANDSTONE: return Color(0.78f, 0.66f, 0.43f);
		case MUD: return Color(0.30f, 0.24f, 0.16f);
		case LIMESTONE: return Color(0.80f, 0.78f, 0.69f);
		case LAVA: return Color(1.0f, 0.45f, 0.05f);
		case GRAVEL: return Color(0.58f, 0.57f, 0.57f);
		default: return Color(1, 0, 1);
	}
}

const char *VoxelWorld::block_name(uint8_t b) {
	switch (b) {
		case GRASS: return "grass";
		case DIRT: return "dirt";
		case STONE: return "stone";
		case SAND: return "sand";
		case WOOD: return "wood";
		case LEAVES: return "leaves";
		case WATER: return "water";
		case TRUNK: return "trunk";
		case LOG: return "log";
		case COAL_ORE: return "coal ore";
		case IRON_ORE: return "iron ore";
		case TABLE: return "crafting table";
		case FURNACE: return "furnace";
		case SNOW: return "snow";
		case SANDSTONE: return "sandstone";
		case MUD: return "mud";
		case LIMESTONE: return "limestone";
		case LAVA: return "lava";
		case GRAVEL: return "gravel";
		default: return "?";
	}
}

uint8_t VoxelWorld::get_block(int x, int y, int z) const {
	if (x < 0 || y < 0 || z < 0 || x >= SX || y >= SY || z >= SZ || blocks.empty()) {
		return AIR;
	}
	return blocks[index(x, y, z)];
}

int VoxelWorld::surface_height(int x, int z) const {
	for (int y = SY - 1; y >= 0; y--) {
		if (get_block(x, y, z) != AIR) {
			return y;
		}
	}
	return 0;
}

void VoxelWorld::generate(int p_seed) {
	spawn_hash = (uint32_t)p_seed * 2246822519u;
	world_seed = p_seed;
	changes.clear();

	Ref<FastNoiseLite> n_low, n_isl, n_hill;
	n_low.instantiate();
	n_isl.instantiate();
	n_hill.instantiate();
	n_low->set_seed(p_seed);
	n_low->set_noise_type(FastNoiseLite::TYPE_SIMPLEX_SMOOTH);
	n_low->set_frequency(0.012f);
	n_low->set_fractal_octaves(4);
	n_isl->set_seed(p_seed + 101);
	n_isl->set_noise_type(FastNoiseLite::TYPE_SIMPLEX_SMOOTH);
	n_isl->set_frequency(0.035f);
	n_isl->set_fractal_octaves(3);
	n_hill->set_seed(p_seed + 202);
	n_hill->set_noise_type(FastNoiseLite::TYPE_SIMPLEX_SMOOTH);
	n_hill->set_frequency(0.05f);
	n_hill->set_fractal_octaves(3);

	// The big landmass is a blob around a seed-chosen center, bent by noise.
	uint32_t hs = (uint32_t)p_seed * 2654435761u;
	float ccx = SX * (0.40f + 0.20f * (float)((hs >> 8) & 255) / 255.0f);
	float ccz = SZ * (0.40f + 0.20f * (float)((hs >> 16) & 255) / 255.0f);
	float radius = SX * 0.45f;

	const int N = SX * SZ;
	std::vector<float> val(N), hill(N);
	for (int z = 0; z < SZ; z++) {
		for (int x = 0; x < SX; x++) {
			float d = std::sqrt((x - ccx) * (x - ccx) + (z - ccz) * (z - ccz)) / radius;
			float c = 1.0f - d;
			if (c < 0) c = 0;
			c = c * c * (3.0f - 2.0f * c); // smoothstep
			val[z * SX + x] = 1.1f * c + 0.5f * n_low->get_noise_2d((float)x, (float)z) + 0.3f * n_isl->get_noise_2d((float)x, (float)z);
			hill[z * SX + x] = n_hill->get_noise_2d((float)x, (float)z);
		}
	}

	// Biomes, rivers, lakes, caves, lava and trees are made by worldgen.h from the seed.
	wg::Out gen;
	wg::generate(p_seed, SX, SY, SZ, SEA, val, hill, gen);
	blocks.swap(gen.blocks);
	ground.swap(gen.ground);
	trees.clear();
	for (const auto &t : gen.trees) {
		trees.push_back(Vector3i(t[0], t[1], t[2]));
	}

	// Saved player changes go on top of the generated world before it is meshed.
	for (const auto &c : pending) {
		if (c.first < blocks.size()) {
			blocks[c.first] = c.second;
			changes[c.first] = c.second;
		}
	}
	pending.clear();

	if (chunks.empty()) {
		Ref<Shader> terrain_shader;
		terrain_shader.instantiate();
		terrain_shader->set_code(String(TERRAIN_SHADER));
		material.instantiate();
		material->set_shader(terrain_shader);

		Ref<Shader> water_shader;
		water_shader.instantiate();
		water_shader->set_code(String(WATER_SHADER));
		water_material.instantiate();
		water_material->set_shader(water_shader);

		Ref<Shader> lava_shader;
		lava_shader.instantiate();
		lava_shader->set_code(String(LAVA_SHADER));
		lava_material.instantiate();
		lava_material->set_shader(lava_shader);

		chunks.resize(CX * CY * CZ);
		for (int cy = 0; cy < CY; cy++) {
			for (int cz = 0; cz < CZ; cz++) {
				for (int cx = 0; cx < CX; cx++) {
					Chunk &c = chunks[(cy * CZ + cz) * CX + cx];
					c.body = memnew(StaticBody3D);
					c.mesh = memnew(MeshInstance3D);
					c.water = memnew(MeshInstance3D);
					c.water->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
					c.lava = memnew(MeshInstance3D);
					c.lava->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
					c.shape = memnew(CollisionShape3D);
					c.body->add_child(c.mesh);
					c.body->add_child(c.water);
					c.body->add_child(c.lava);
					c.body->add_child(c.shape);
					add_child(c.body);
				}
			}
		}
	}

	for (int cy = 0; cy < CY; cy++) {
		for (int cz = 0; cz < CZ; cz++) {
			for (int cx = 0; cx < CX; cx++) {
				rebuild_chunk(cx, cy, cz);
			}
		}
	}
}

// The first spawn: on land (grass), a few blocks from a tree, with head room.
Vector3 VoxelWorld::find_spawn() const {
	auto ok = [&](int x, int z, int &h) {
		if (x < 1 || z < 1 || x >= SX - 1 || z >= SZ - 1) return false;
		h = ground[z * SX + x];
		return h >= SEA + 3 && get_block(x, h, z) == GRASS && get_block(x, h + 1, z) == AIR && get_block(x, h + 2, z) == AIR;
	};
	static const int DX[4] = { 1, -1, 0, 0 };
	static const int DZ[4] = { 0, 0, 1, -1 };
	size_t n = trees.size();
	for (size_t i = 0; i < n; i++) {
		Vector3i t = trees[(spawn_hash + i) % n];
		for (int off = 3; off <= 5; off++) {
			for (int d = 0; d < 4; d++) {
				int x = t.x + DX[d] * off, z = t.z + DZ[d] * off, h;
				if (ok(x, z, h)) return Vector3(x + 0.5f, h + 1.2f, z + 0.5f);
			}
		}
	}
	for (int z = 1; z < SZ - 1; z++) {
		for (int x = 1; x < SX - 1; x++) {
			int h;
			if (ok(x, z, h)) return Vector3(x + 0.5f, h + 1.2f, z + 0.5f);
		}
	}
	return Vector3(SX / 2, SY - 2, SZ / 2);
}

void VoxelWorld::mark_dirty(int cx, int cy, int cz) {
	if (batching) {
		dirty.push_back((cy * CZ + cz) * CX + cx);
	} else {
		rebuild_chunk(cx, cy, cz);
	}
}

void VoxelWorld::end_batch() {
	batching = false;
	std::sort(dirty.begin(), dirty.end());
	dirty.erase(std::unique(dirty.begin(), dirty.end()), dirty.end());
	for (int i : dirty) {
		rebuild_chunk(i % CX, i / (CX * CZ), (i / CX) % CZ);
	}
	dirty.clear();
}

void VoxelWorld::set_block(int x, int y, int z, uint8_t b) {
	if (x < 0 || y < 0 || z < 0 || x >= SX || y >= SY || z >= SZ) {
		return;
	}
	blocks[index(x, y, z)] = b;
	changes[(uint32_t)index(x, y, z)] = b;
	int cx = x / CS, cy = y / CS, cz = z / CS;
	mark_dirty(cx, cy, cz);
	// Neighbor chunks share faces with this one, so rebuild them too.
	if (x % CS == 0 && cx > 0) mark_dirty(cx - 1, cy, cz);
	if (x % CS == CS - 1 && cx < CX - 1) mark_dirty(cx + 1, cy, cz);
	if (y % CS == 0 && cy > 0) mark_dirty(cx, cy - 1, cz);
	if (y % CS == CS - 1 && cy < CY - 1) mark_dirty(cx, cy + 1, cz);
	if (z % CS == 0 && cz > 0) mark_dirty(cx, cy, cz - 1);
	if (z % CS == CS - 1 && cz < CZ - 1) mark_dirty(cx, cy, cz + 1);
}

void VoxelWorld::rebuild_chunk(int cx, int cy, int cz) {
	Chunk &c = chunks[(cy * CZ + cz) * CX + cx];

	// Face normal N, and tangents U and V with U x V = N.
	// Corners go clockwise seen from outside, which is Godot's front face.
	static const int N[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
	static const int U[6][3] = { { 0, 1, 0 }, { 0, 0, 1 }, { 0, 0, 1 }, { 1, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } };
	static const int V[6][3] = { { 0, 0, 1 }, { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 }, { 1, 0, 0 } };

	PackedVector3Array verts, norms, wverts, wnorms, lverts, lnorms;
	PackedColorArray cols;
	PackedInt32Array idx, widx, lidx;

	for (int y = 0; y < CS; y++) {
		for (int z = 0; z < CS; z++) {
			for (int x = 0; x < CS; x++) {
				int wx = cx * CS + x, wy = cy * CS + y, wz = cz * CS + z;
				uint8_t b = get_block(wx, wy, wz);
				if (b == AIR) continue;

				for (int f = 0; f < 6; f++) {
					uint8_t nb = get_block(wx + N[f][0], wy + N[f][1], wz + N[f][2]);
					if (b == WATER || b == LAVA) {
						if (nb != AIR) continue; // a liquid shows only where it meets air
					} else if (is_solid(nb)) {
						continue; // hidden face
					}

					Vector3 o(wx + (N[f][0] > 0 ? 1 : 0), wy + (N[f][1] > 0 ? 1 : 0), wz + (N[f][2] > 0 ? 1 : 0));
					Vector3 u(U[f][0], U[f][1], U[f][2]);
					Vector3 v(V[f][0], V[f][1], V[f][2]);
					Vector3 n(N[f][0], N[f][1], N[f][2]);

					if (b == LAVA) {
						int base = lverts.size();
						lverts.push_back(o);
						lverts.push_back(o + v);
						lverts.push_back(o + u + v);
						lverts.push_back(o + u);
						for (int k = 0; k < 4; k++) lnorms.push_back(n);
						lidx.push_back(base + 0);
						lidx.push_back(base + 1);
						lidx.push_back(base + 2);
						lidx.push_back(base + 0);
						lidx.push_back(base + 2);
						lidx.push_back(base + 3);
						continue;
					}

					if (b == WATER) {
						int base = wverts.size();
						wverts.push_back(o);
						wverts.push_back(o + v);
						wverts.push_back(o + u + v);
						wverts.push_back(o + u);
						for (int k = 0; k < 4; k++) wnorms.push_back(n);
						widx.push_back(base + 0);
						widx.push_back(base + 1);
						widx.push_back(base + 2);
						widx.push_back(base + 0);
						widx.push_back(base + 2);
						widx.push_back(base + 3);
						continue;
					}

					Color col = block_color(b);
					if (b == GRASS && f != 2) col = block_color(DIRT); // grass only on top
					uint32_t h = (uint32_t)wx * 73856093u ^ (uint32_t)wy * 19349663u ^ (uint32_t)wz * 83492791u;
					float jitter = ((h ^ (h >> 15)) & 255) / 255.0f * 0.05f - 0.025f;
					if ((b == COAL_ORE || b == IRON_ORE) && ((h >> 5) % 3) == 0) col = block_color(STONE); // speckled ore
					col.r += jitter;
					col.g += jitter;
					col.b += jitter;

					// Baked ambient occlusion: each corner gets darker when solid blocks touch it.
					static const int SU[4] = { 0, 0, 1, 1 };
					static const int SV[4] = { 0, 1, 1, 0 };
					float ao[4];
					for (int k = 0; k < 4; k++) {
						int su = SU[k] ? 1 : -1, sv = SV[k] ? 1 : -1;
						int bx = wx + N[f][0], by = wy + N[f][1], bz = wz + N[f][2];
						bool s1 = is_solid(get_block(bx + su * U[f][0], by + su * U[f][1], bz + su * U[f][2]));
						bool s2 = is_solid(get_block(bx + sv * V[f][0], by + sv * V[f][1], bz + sv * V[f][2]));
						bool sc = is_solid(get_block(bx + su * U[f][0] + sv * V[f][0], by + su * U[f][1] + sv * V[f][1], bz + su * U[f][2] + sv * V[f][2]));
						int lvl = (s1 && s2) ? 0 : 3 - ((int)s1 + (int)s2 + (int)sc);
						ao[k] = (float)lvl / 3.0f;
					}

					int base = verts.size();
					verts.push_back(o);
					verts.push_back(o + v);
					verts.push_back(o + u + v);
					verts.push_back(o + u);
					for (int k = 0; k < 4; k++) {
						norms.push_back(n);
						cols.push_back(Color(col.r, col.g, col.b, 0.40f + 0.60f * ao[k]));
					}
					if (ao[1] + ao[3] > ao[0] + ao[2]) {
						// split the square along the other diagonal so the shading has no seam
						idx.push_back(base + 1);
						idx.push_back(base + 2);
						idx.push_back(base + 3);
						idx.push_back(base + 1);
						idx.push_back(base + 3);
						idx.push_back(base + 0);
					} else {
						idx.push_back(base + 0);
						idx.push_back(base + 1);
						idx.push_back(base + 2);
						idx.push_back(base + 0);
						idx.push_back(base + 2);
						idx.push_back(base + 3);
					}
				}
			}
		}
	}

	// Solid blocks: mesh plus collision.
	if (verts.size() == 0) {
		c.mesh->set_mesh(Ref<Mesh>());
		c.shape->set_shape(Ref<Shape3D>());
	} else {
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = verts;
		arrays[Mesh::ARRAY_NORMAL] = norms;
		arrays[Mesh::ARRAY_COLOR] = cols;
		arrays[Mesh::ARRAY_INDEX] = idx;

		Ref<ArrayMesh> mesh;
		mesh.instantiate();
		mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
		mesh->surface_set_material(0, material);
		c.mesh->set_mesh(mesh);

		Ref<ConcavePolygonShape3D> shape = mesh->create_trimesh_shape();
		c.shape->set_shape(shape);
	}

	// Water: see-through mesh, no collision.
	if (wverts.size() == 0) {
		c.water->set_mesh(Ref<Mesh>());
	} else {
		Array warrays;
		warrays.resize(Mesh::ARRAY_MAX);
		warrays[Mesh::ARRAY_VERTEX] = wverts;
		warrays[Mesh::ARRAY_NORMAL] = wnorms;
		warrays[Mesh::ARRAY_INDEX] = widx;

		Ref<ArrayMesh> wmesh;
		wmesh.instantiate();
		wmesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, warrays);
		wmesh->surface_set_material(0, water_material);
		c.water->set_mesh(wmesh);
	}

	// Lava: glowing mesh, no collision (the player sinks in it and burns).
	if (lverts.size() == 0) {
		c.lava->set_mesh(Ref<Mesh>());
	} else {
		Array larrays;
		larrays.resize(Mesh::ARRAY_MAX);
		larrays[Mesh::ARRAY_VERTEX] = lverts;
		larrays[Mesh::ARRAY_NORMAL] = lnorms;
		larrays[Mesh::ARRAY_INDEX] = lidx;

		Ref<ArrayMesh> lmesh;
		lmesh.instantiate();
		lmesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, larrays);
		lmesh->surface_set_material(0, lava_material);
		c.lava->set_mesh(lmesh);
	}
}

// Walks the grid cell by cell along a ray. `dir` must be normalized. Water is ignored.
bool VoxelWorld::raycast(const Vector3 &o, const Vector3 &d, float max_dist, Vector3i &hit, Vector3i &prev) const {
	const float INF = 1e30f;
	int cx = (int)std::floor(o.x), cy = (int)std::floor(o.y), cz = (int)std::floor(o.z);
	int sx = d.x > 0 ? 1 : -1, sy = d.y > 0 ? 1 : -1, sz = d.z > 0 ? 1 : -1;
	float tdx = d.x != 0 ? std::fabs(1.0f / d.x) : INF;
	float tdy = d.y != 0 ? std::fabs(1.0f / d.y) : INF;
	float tdz = d.z != 0 ? std::fabs(1.0f / d.z) : INF;
	float tmx = d.x != 0 ? (d.x > 0 ? (cx + 1 - o.x) : (o.x - cx)) * tdx : INF;
	float tmy = d.y != 0 ? (d.y > 0 ? (cy + 1 - o.y) : (o.y - cy)) * tdy : INF;
	float tmz = d.z != 0 ? (d.z > 0 ? (cz + 1 - o.z) : (o.z - cz)) * tdz : INF;

	float t = 0;
	prev = Vector3i(cx, cy, cz);
	while (true) {
		if (tmx < tmy && tmx < tmz) {
			cx += sx;
			t = tmx;
			tmx += tdx;
		} else if (tmy < tmz) {
			cy += sy;
			t = tmy;
			tmy += tdy;
		} else {
			cz += sz;
			t = tmz;
			tmz += tdz;
		}
		if (t > max_dist) return false;
		if (is_solid(get_block(cx, cy, cz))) {
			hit = Vector3i(cx, cy, cz);
			return true;
		}
		prev = Vector3i(cx, cy, cz);
	}
}
