#pragma once

#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/vector3.hpp>
#include <godot_cpp/variant/vector3i.hpp>

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace godot;

// A finite blocky Earth map: a grid of 1 meter cubes, split into 16x16x16 chunks.
// Exactly 3/4 of the map columns are sea, 1/4 land (one big landmass plus islands).
// Step 8: forest, plains, hills, desert, snow mountains and wetland biomes; rivers from the hills to the sea;
// lakes; limestone caves and lava tubes with lava deep down. The terrain itself is made in worldgen.h.
class VoxelWorld : public Node3D {
	GDCLASS(VoxelWorld, Node3D)

public:
	static constexpr int SX = 192, SY = 64, SZ = 192; // world size in blocks
	static constexpr int CS = 16; // chunk size
	static constexpr int CX = SX / CS, CY = SY / CS, CZ = SZ / CS;
	static constexpr int SEA = 26; // top water block height
	static constexpr uint32_t GEN_VERSION = 2; // generation version: an old save keeps making the same world (v2 = biomes, rivers, caves, lava)

	// WOOD is the wood plank block/item. TRUNK is a standing tree trunk (only an axe cuts it), LOG is a fallen, cut log.
	// Ids 14 to 19 are the step 8 world blocks. Item ids start at 20, so blocks must stay below 20.
	enum Block : uint8_t { AIR = 0, GRASS, DIRT, STONE, SAND, WOOD, LEAVES, WATER, TRUNK, LOG, COAL_ORE, IRON_ORE, TABLE, FURNACE, SNOW, SANDSTONE, MUD, LIMESTONE, LAVA, GRAVEL, BLOCK_COUNT };

protected:
	static void _bind_methods();

private:
	struct Chunk {
		StaticBody3D *body = nullptr;
		MeshInstance3D *mesh = nullptr;
		MeshInstance3D *water = nullptr;
		MeshInstance3D *lava = nullptr;
		CollisionShape3D *shape = nullptr;
	};

	std::vector<uint8_t> blocks;
	std::vector<int> ground; // terrain top height per column (before trees)
	std::vector<Vector3i> trees; // trunk base cells
	std::vector<Chunk> chunks;
	Ref<ShaderMaterial> material;
	Ref<ShaderMaterial> water_material;
	Ref<ShaderMaterial> lava_material;
	uint32_t spawn_hash = 0;
	bool batching = false;
	int world_seed = 0;
	std::unordered_map<uint32_t, uint8_t> changes; // only what players changed, never the whole planet
	std::vector<std::pair<uint32_t, uint8_t>> pending; // changes loaded from a save, applied by generate()
	std::vector<int> dirty;

	int index(int x, int y, int z) const { return (y * SZ + z) * SX + x; }
	void rebuild_chunk(int cx, int cy, int cz);
	void mark_dirty(int cx, int cy, int cz);

public:
	static bool is_solid(uint8_t b) { return b != AIR && b != WATER && b != LAVA; }
	static bool is_liquid(uint8_t b) { return b == WATER || b == LAVA; }

	void generate(int p_seed);
	uint8_t get_block(int x, int y, int z) const;
	void set_block(int x, int y, int z, uint8_t b);
	int surface_height(int x, int z) const;
	int terrain_height(int x, int z) const { return ground.empty() ? 0 : ground[z * SX + x]; }
	void begin_batch() { batching = true; }
	int get_seed() const { return world_seed; }
	const std::unordered_map<uint32_t, uint8_t> &get_changes() const { return changes; }
	void set_pending_changes(const std::vector<std::pair<uint32_t, uint8_t>> &c) { pending = c; }
	void end_batch();
	Vector3 find_spawn() const;
	bool raycast(const Vector3 &origin, const Vector3 &dir, float max_dist, Vector3i &hit, Vector3i &prev) const;

	static Color block_color(uint8_t b);
	static const char *block_name(uint8_t b);
};
