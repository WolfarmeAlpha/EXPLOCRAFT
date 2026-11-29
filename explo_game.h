#pragma once

#include "explo_player.h"
#include "voxel_world.h"

#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/procedural_sky_material.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>

using namespace godot;

// Root node of the game: builds sky, sun, moon, world and player, and runs the day/night cycle.
class ExploGame : public Node3D {
	GDCLASS(ExploGame, Node3D)

protected:
	static void _bind_methods();
	void _notification(int p_what);

private:
	static constexpr float DAY_SECONDS = 1200.0f; // one day and night = 20 minutes

	Ref<ProceduralSkyMaterial> sky_mat;
	Ref<Environment> env;
	DirectionalLight3D *sun = nullptr;
	DirectionalLight3D *moon = nullptr;
	MeshInstance3D *moon_mesh = nullptr;
	MeshInstance3D *stars = nullptr;
	Ref<StandardMaterial3D> stars_mat;
	Label *clock = nullptr;
	ExploPlayer *player = nullptr;
	VoxelWorld *world = nullptr;
	float save_t = 0.0f; // seconds since the last automatic save
	float tod = 0.30f; // time of day, 0..1 (0.25 sunrise, 0.5 noon, 0.75 sunset, 0 midnight)

	void make_stars();
	void update_sky();
	Ref<FileAccess> open_save();
	void save_game();
	void new_world();

public:
	void _ready() override;
	void _process(double delta) override;
};
