#include "explo_game.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/basis.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <random>
#include <utility>
#include <vector>

void ExploGame::_bind_methods() {}

// ---------- saving ----------
// File layout: magic, save format, generation version, seed, time of day, number of changes,
// then the changes (cell index + block), then the player (216 bytes).
// Only what players changed is saved, never the whole planet.
static const uint32_t SAVE_MAGIC = 0x4C505845u; // "EXPL"
static const uint32_t SAVE_FORMAT = 1u;
static const uint64_t PLAYER_BYTES = 216u;

void ExploGame::_notification(int p_what) {
	// 1006 = window close request, 2015 = app paused (Android), 2017 = app lost focus
	if (p_what == 1006 || p_what == 2015 || p_what == 2017) {
		save_game();
	}
}

// Opens the save and leaves the file position at the seed. Returns an empty ref when there is no usable save.
Ref<FileAccess> ExploGame::open_save() {
	static const char *paths[2] = { "user://explocraft.sav", "user://explocraft.tmp" };
	for (int i = 0; i < 2; i++) {
		if (!FileAccess::file_exists(paths[i])) continue;
		Ref<FileAccess> f = FileAccess::open(paths[i], FileAccess::READ);
		if (f.is_null()) continue;
		if (f->get_length() < 24 + PLAYER_BYTES) continue;
		uint32_t magic = f->get_32();
		uint32_t format = f->get_32();
		uint32_t gen = f->get_32();
		if (magic != SAVE_MAGIC || format != SAVE_FORMAT || gen != VoxelWorld::GEN_VERSION) continue;
		f->seek(20);
		uint32_t n = f->get_32();
		if (f->get_length() != 24 + (uint64_t)n * 5 + PLAYER_BYTES) continue;
		f->seek(12);
		return f;
	}
	return Ref<FileAccess>();
}

void ExploGame::save_game() {
	if (!world || !player) return;
	Ref<FileAccess> f = FileAccess::open("user://explocraft.tmp", FileAccess::WRITE);
	if (f.is_null()) return;
	f->store_32(SAVE_MAGIC);
	f->store_32(SAVE_FORMAT);
	f->store_32(VoxelWorld::GEN_VERSION);
	f->store_32((uint32_t)world->get_seed());
	f->store_float(tod);
	const auto &ch = world->get_changes();
	f->store_32((uint32_t)ch.size());
	for (const auto &kv : ch) {
		f->store_32(kv.first);
		f->store_8(kv.second);
	}
	player->save_state(f);
	f->close();

	Ref<DirAccess> d = DirAccess::open("user://");
	if (d.is_valid()) {
		if (d->file_exists("explocraft.sav")) d->remove("explocraft.sav");
		d->rename("explocraft.tmp", "explocraft.sav");
	}
}

// A new random universe: new seed, empty bag, back at the spawn point, morning.
void ExploGame::new_world() {
	std::random_device rd;
	int seed = (int)(rd() & 0x7fffffffu);
	world->generate(seed);
	tod = 0.30f;
	player->reset_new(world->find_spawn());
	update_sky();
	save_game();
}

// Rotation that makes a light's -Z axis point along `forward`.
static Basis aim(const Vector3 &forward) {
	Vector3 z = (-forward).normalized();
	Vector3 x = Vector3(0, 1, 0).cross(z).normalized();
	Vector3 y = z.cross(x);
	return Basis(x, y, z);
}

static float clamp01(float v) {
	return v < 0 ? 0 : (v > 1 ? 1 : v);
}


// A dome of colorful stars: small camera-facing squares, drawn far away.
void ExploGame::make_stars() {
	const float TWO_PI_F = 6.2831853f;
	const int COUNT = 1400;
	const float R = 380.0f;
	std::mt19937 rng(777);
	std::uniform_real_distribution<float> U(0.0f, 1.0f);

	PackedVector3Array verts;
	PackedColorArray cols;
	PackedInt32Array idx;
	for (int i = 0; i < COUNT; i++) {
		float y = U(rng) * 2.0f - 1.0f;
		float phi = U(rng) * TWO_PI_F;
		float rr = std::sqrt(1.0f - y * y);
		Vector3 d(rr * std::cos(phi), y, rr * std::sin(phi));
		Vector3 ref = std::fabs(d.y) < 0.9f ? Vector3(0, 1, 0) : Vector3(1, 0, 0);
		Vector3 t1 = d.cross(ref).normalized();
		Vector3 t2 = d.cross(t1);

		float b = U(rng);
		float sz = 0.7f + 2.2f * b * b * b; // most stars are small, a few are big
		float br = 0.45f + 0.55f * U(rng);
		float pick = U(rng);
		Color c;
		if (pick < 0.55f) c = Color(0.92f, 0.94f, 1.0f);
		else if (pick < 0.75f) c = Color(0.6f, 0.75f, 1.0f);
		else if (pick < 0.90f) c = Color(1.0f, 0.9f, 0.6f);
		else c = Color(1.0f, 0.6f, 0.5f);
		c = Color(c.r * br, c.g * br, c.b * br, 1.0f);

		Vector3 p = d * R;
		int base = verts.size();
		verts.push_back(p - t1 * sz - t2 * sz);
		verts.push_back(p + t1 * sz - t2 * sz);
		verts.push_back(p + t1 * sz + t2 * sz);
		verts.push_back(p - t1 * sz + t2 * sz);
		for (int k = 0; k < 4; k++) cols.push_back(c);
		idx.push_back(base + 0);
		idx.push_back(base + 1);
		idx.push_back(base + 2);
		idx.push_back(base + 0);
		idx.push_back(base + 2);
		idx.push_back(base + 3);
	}

	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = verts;
	arrays[Mesh::ARRAY_COLOR] = cols;
	arrays[Mesh::ARRAY_INDEX] = idx;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);

	stars_mat.instantiate();
	stars_mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	stars_mat->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	stars_mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	stars_mat->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	mesh->surface_set_material(0, stars_mat);

	stars = memnew(MeshInstance3D);
	stars->set_mesh(mesh);
	stars->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	add_child(stars);
}

void ExploGame::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) return;

	// Sky and ambient light (colors are updated every frame by update_sky)
	sky_mat.instantiate();
	Ref<Sky> sky;
	sky.instantiate();
	sky->set_material(sky_mat);
	env.instantiate();
	env->set_background(Environment::BG_SKY);
	env->set_sky(sky);
	env->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);

	// Look: film-like tone mapping, a little more color, haze that fades far land into the sky,
	// and a bigger glowing sun.
	env->set_tonemap_mode(Environment::TONE_MAPPER_FILMIC);
	env->set_adjustment_enabled(true);
	env->set_adjustment_contrast(1.05f);
	env->set_adjustment_saturation(1.12f);
	env->set_fog_enabled(true);
	env->set_fog_density(0.004f);
	env->set_fog_sky_affect(0.0f);
	env->set_fog_sun_scatter(0.25f);
	sky_mat->set_sun_angle_max(35.0f);
	sky_mat->set_sun_curve(0.07f);
	WorldEnvironment *we = memnew(WorldEnvironment);
	we->set_environment(env);
	add_child(we);

	// Sun and moon lights
	sun = memnew(DirectionalLight3D);
	sun->set_shadow(true);
	sun->set_shadow_mode(DirectionalLight3D::SHADOW_PARALLEL_4_SPLITS);
	sun->set_param(Light3D::PARAM_SHADOW_MAX_DISTANCE, 150.0f);
	sun->set_param(Light3D::PARAM_SHADOW_NORMAL_BIAS, 1.0f);
	add_child(sun);
	moon = memnew(DirectionalLight3D);
	moon->set_color(Color(0.6f, 0.7f, 1.0f));
	moon->set_shadow(true);
	moon->set_shadow_mode(DirectionalLight3D::SHADOW_PARALLEL_2_SPLITS);
	moon->set_param(Light3D::PARAM_SHADOW_MAX_DISTANCE, 100.0f);
	moon->set_param(Light3D::PARAM_SHADOW_NORMAL_BIAS, 1.0f);
	add_child(moon);

	// Visible moon in the sky (a glowing ball that follows the player)
	Ref<SphereMesh> sphere;
	sphere.instantiate();
	sphere->set_radius(14.0f);
	sphere->set_height(28.0f);
	sphere->set_radial_segments(24);
	sphere->set_rings(12);
	Ref<StandardMaterial3D> mm;
	mm.instantiate();
	mm->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	mm->set_albedo(Color(0.92f, 0.94f, 1.0f));
	sphere->set_material(mm);
	moon_mesh = memnew(MeshInstance3D);
	moon_mesh->set_mesh(sphere);
	moon_mesh->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	add_child(moon_mesh);

	make_stars();

	// World
	world = memnew(VoxelWorld);
	add_child(world);
	player = memnew(ExploPlayer);
	player->set_world(world);

	// Continue the saved world if there is one, else make a new random world.
	Ref<FileAccess> f = open_save();
	bool loaded = f.is_valid();
	if (loaded) {
		int seed = (int)f->get_32();
		float t = f->get_float();
		tod = (t >= 0.0f && t < 1.0f) ? t : 0.30f;
		uint32_t n = f->get_32();
		std::vector<std::pair<uint32_t, uint8_t>> ch;
		ch.reserve(n);
		for (uint32_t i = 0; i < n; i++) {
			uint32_t idx = f->get_32();
			uint8_t b = f->get_8();
			ch.emplace_back(idx, b);
		}
		world->set_pending_changes(ch);
		world->generate(seed);
	} else {
		std::random_device rd;
		world->generate((int)(rd() & 0x7fffffffu));
	}

	// Player: first spawn is on land, a few blocks from a tree
	player->set_spawn(world->find_spawn());
	add_child(player);
	if (loaded) {
		player->load_state(f);
		f->close();
	}

	// Clock at the top of the screen
	CanvasLayer *hud = memnew(CanvasLayer);
	add_child(hud);
	clock = memnew(Label);
	clock->set_anchors_preset(Control::PRESET_TOP_WIDE);
	clock->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	clock->set_position(Vector2(0, 10));
	clock->add_theme_font_size_override("font_size", 22);
	hud->add_child(clock);

	update_sky();
}

void ExploGame::_process(double delta) {
	if (Engine::get_singleton()->is_editor_hint() || !sun) return;
	tod += (float)delta / DAY_SECONDS;
	if (tod >= 1.0f) tod -= 1.0f;
	update_sky();

	// Automatic saving every 30 seconds (also when the game is closed or paused).
	save_t += (float)delta;
	if (save_t >= 30.0f) {
		save_t = 0.0f;
		save_game();
	}
	if (player && player->take_new_world()) {
		new_world();
		save_t = 0.0f;
	}
}

void ExploGame::update_sky() {
	const float TWO_PI = 6.2831853f;
	float a = (tod - 0.25f) * TWO_PI; // sun angle: 0 = sunrise, PI/2 = noon
	float s = std::sin(a); // sun height: +1 noon, -1 midnight
	Vector3 sun_dir = Vector3(std::cos(a), s, 0.35f).normalized(); // direction to the sun
	Vector3 moon_dir = Vector3(-std::cos(a), -s, 0.35f).normalized(); // the moon is opposite

	// Lights shine from the sun/moon toward the ground.
	sun->set_transform(Transform3D(aim(-sun_dir), Vector3()));
	moon->set_transform(Transform3D(aim(-moon_dir), Vector3()));

	float sun_e = clamp01(s * 3.0f);
	float moon_e = clamp01(-s * 3.0f) * 0.45f;
	sun->set_param(Light3D::PARAM_ENERGY, sun_e);
	sun->set_visible(sun_e > 0.001f);
	// Warm light near the horizon, white at noon.
	sun->set_color(Color(1.0f, 0.6f, 0.35f).lerp(Color(1.0f, 0.97f, 0.9f), clamp01(s * 3.0f)));
	moon->set_param(Light3D::PARAM_ENERGY, moon_e);
	moon->set_visible(moon_e > 0.001f);

	// Sky colors: day -> night, with an orange glow at sunrise and sunset.
	float day = clamp01((s + 0.12f) / 0.35f);
	float tw = clamp01(1.0f - std::fabs(s) / 0.2f);
	Color top = Color(0.01f, 0.015f, 0.05f).lerp(Color(0.25f, 0.45f, 0.85f), day);
	Color hor = Color(0.03f, 0.04f, 0.09f).lerp(Color(0.65f, 0.75f, 0.90f), day);
	hor = hor.lerp(Color(0.95f, 0.5f, 0.25f), tw * 0.7f);
	Color gnd = Color(0.01f, 0.01f, 0.02f).lerp(Color(0.30f, 0.28f, 0.26f), day);
	sky_mat->set_sky_top_color(top);
	sky_mat->set_sky_horizon_color(hor);
	sky_mat->set_ground_horizon_color(hor);
	sky_mat->set_ground_bottom_color(gnd);
	env->set_fog_light_color(hor); // far land fades into the horizon color

	// Ambient light: soft bluish moonlight at night.
	env->set_ambient_light_color(Color(0.08f, 0.10f, 0.20f).lerp(Color(0.52f, 0.57f, 0.65f), day));
	env->set_ambient_light_energy(1.0f);

	// The moon ball sits far away in the moon direction, and follows the player.
	Vector3 center = player ? player->get_global_position() : Vector3();
	moon_mesh->set_global_position(center + moon_dir * 300.0f);
	moon_mesh->set_visible(moon_dir.y > -0.1f);

	// Stars fade in when the sun is down and turn slowly with the sky.
	float star_a = clamp01((-s - 0.02f) / 0.25f);
	stars_mat->set_albedo(Color(1, 1, 1, star_a));
	stars->set_visible(star_a > 0.001f);
	stars->set_global_transform(Transform3D(Basis(Vector3(0, 0, 1), tod * TWO_PI), center));

	if (clock) {
		float hours = tod * 24.0f;
		int hh = (int)hours;
		int mm = (int)((hours - hh) * 60.0f);
		clock->set_text(UtilityFunctions::str("Time ", hh, ":", (mm < 10 ? "0" : ""), mm));
	}
}
