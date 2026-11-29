#pragma once

#include "items.h"
#include "voxel_world.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>

using namespace godot;

// First-person player: controls, health/hunger/thirst, inventory, hotbar, tools and crafting.
class ExploPlayer : public CharacterBody3D {
	GDCLASS(ExploPlayer, CharacterBody3D)

protected:
	static void _bind_methods();

private:
	static constexpr int BUTTONS = 7; // JUMP, DIG, PLACE, NEXT, DRINK, BAG, CRAFT
	static constexpr int ROWS = 7; // recipe rows per page
	static constexpr int HOTBAR = 9; // slots 0..8 are the hotbar
	static constexpr int SLOTS = 36; // slots 9..35 are the bag
	static constexpr int STACK = 64;
	static constexpr float MAX_STAT = 20.0f;
	static constexpr float LAVA_DAMAGE = 8.0f; // health lost per second in lava

	struct Slot {
		uint8_t type = 0;
		int count = 0;
	};

	VoxelWorld *world = nullptr;
	Camera3D *camera = nullptr;
	Label *info = nullptr;
	Label *crosshair = nullptr;
	Label *msg = nullptr;
	ColorRect *btn_bg[BUTTONS] = {};
	ColorRect *bar_bg[3] = {};
	ColorRect *bar_fill[3] = {};

	// inventory UI
	ColorRect *panel = nullptr;
	Label *panel_title = nullptr;
	Label *panel_hint = nullptr;
	ColorRect *slot_bg[SLOTS] = {};
	ColorRect *slot_icon[SLOTS] = {};
	Label *slot_lbl[SLOTS] = {};
	Label *slot_nm[SLOTS] = {};
	Label *held_lbl = nullptr;

	// crafting UI
	ColorRect *cr_panel = nullptr;
	Label *cr_title = nullptr;
	Label *cr_hint = nullptr;
	ColorRect *cr_row[ROWS] = {};
	Label *cr_lbl[ROWS] = {};
	ColorRect *cr_nav[2] = {};
	ColorRect *nw_btn = nullptr;
	Label *nw_lbl = nullptr;
	bool new_world_req = false;
	float nw_confirm = 0.0f;
	bool craft_open = false;
	int craft_page = 0;
	int stations = 1; // bit 0 hand, bit 1 crafting table nearby, bit 2 furnace nearby
	uint32_t rng = 12345u;

	Slot slots[SLOTS];
	int hot = 0; // selected hotbar slot
	int moving = -1; // slot picked up in the bag screen
	bool inv_open = false;

	Vector3 spawn;
	float yaw = 0.0f, pitch = 0.0f;
	bool mobile = false;
	bool jump_queued = false;

	// survival stats
	float health = MAX_STAT, hunger = MAX_STAT, thirst = MAX_STAT;
	float fall_speed = 0.0f, regen_t = 0.0f, starve_t = 0.0f, msg_t = 0.0f;
	float lava_msg = 0.0f; // seconds until the next lava warning

	// touch state
	int move_id = -1, look_id = -1;
	Vector2 move_origin, move_vec;

	static Rect2 button_rect(int i, const Vector2 &vp);
	static Rect2 slot_rect(int i, const Vector2 &vp);
	void do_button(int i);
	void rotate_look(const Vector2 &r);
	bool cast(Vector3i &hit, Vector3i &prev) const;
	bool facing_water() const;
	void dig();
	void place();
	void drink();
	void damage(float amount);
	void die();
	void show_msg(const String &text, float secs);

	bool add_item(uint8_t type);
	void on_slot(int i);
	void click_slot_at(const Vector2 &p, const Vector2 &vp);
	void toggle_inventory();
	static Rect2 newworld_rect(const Vector2 &vp);
	void press_new_world();

	static Rect2 craft_panel_rect(const Vector2 &vp);
	static Rect2 craft_row_rect(int i, const Vector2 &vp);
	static Rect2 craft_nav_rect(int i, const Vector2 &vp);
	uint32_t next_rand();
	int count_item(uint8_t type) const;
	bool take_item(uint8_t type, int n);
	void scan_stations();
	bool can_craft(int idx) const;
	void craft(int idx);
	void toggle_craft();
	void click_craft_at(const Vector2 &p, const Vector2 &vp);
	void refresh_craft(const Vector2 &vp);
	void fell_tree(const Vector3i &hit);
	void refresh_ui(const Vector2 &vp);

public:
	void set_world(VoxelWorld *w) { world = w; }
	bool take_new_world() {
		bool r = new_world_req;
		new_world_req = false;
		return r;
	}
	void save_state(const Ref<FileAccess> &f) const;
	void load_state(const Ref<FileAccess> &f);
	void reset_new(const Vector3 &p);
	void set_spawn(const Vector3 &p) {
		spawn = p;
		set_position(p);
	}

	void _ready() override;
	void _process(double delta) override;
	void _physics_process(double delta) override;
	void _unhandled_input(const Ref<InputEvent> &e) override;
};
