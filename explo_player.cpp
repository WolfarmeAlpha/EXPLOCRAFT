#include "explo_player.h"

#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/input_event_screen_drag.hpp>
#include <godot_cpp/classes/input_event_screen_touch.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/aabb.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

void ExploPlayer::_bind_methods() {}

Rect2 ExploPlayer::button_rect(int i, const Vector2 &vp) {
	switch (i) {
		case 0: return Rect2(vp.x - 190, vp.y - 190, 150, 150); // JUMP
		case 1: return Rect2(vp.x - 360, vp.y - 190, 150, 150); // DIG
		case 2: return Rect2(vp.x - 190, vp.y - 360, 150, 150); // PLACE
		case 3: return Rect2(vp.x - 190, 20, 150, 90); // NEXT hotbar slot
		case 4: return Rect2(vp.x - 360, vp.y - 360, 150, 150); // DRINK
		case 5: return Rect2(vp.x - 360, 20, 150, 90); // BAG
		default: return Rect2(vp.x - 530, 20, 150, 90); // CRAFT
	}
}

Rect2 ExploPlayer::craft_panel_rect(const Vector2 &vp) {
	return Rect2((vp.x - 680.0f) / 2.0f, (vp.y - 500.0f) / 2.0f, 680, 500);
}

Rect2 ExploPlayer::craft_row_rect(int i, const Vector2 &vp) {
	Rect2 pr = craft_panel_rect(vp);
	return Rect2(pr.position.x + 16.0f, pr.position.y + 56.0f + i * 52.0f, 648, 46);
}

Rect2 ExploPlayer::craft_nav_rect(int i, const Vector2 &vp) {
	Rect2 pr = craft_panel_rect(vp);
	if (i == 0) return Rect2(pr.position.x + 16.0f, pr.position.y + 438.0f, 150, 44);
	return Rect2(pr.position.x + 680.0f - 166.0f, pr.position.y + 438.0f, 150, 44);
}

Rect2 ExploPlayer::newworld_rect(const Vector2 &vp) {
	return Rect2((vp.x - 680.0f) / 2.0f + 680.0f - 210.0f, vp.y / 2.0f - 190.0f + 8.0f, 190, 44);
}

Rect2 ExploPlayer::slot_rect(int i, const Vector2 &vp) {
	if (i < HOTBAR) {
		return Rect2((vp.x - 536.0f) / 2.0f + i * 60.0f, vp.y - 76.0f, 56, 56);
	}
	int k = i - HOTBAR, r = k / 9, c = k % 9;
	return Rect2((vp.x - 640.0f) / 2.0f + c * 72.0f, vp.y / 2.0f - 130.0f + r * 72.0f, 64, 64);
}

void ExploPlayer::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) return;
	mobile = OS::get_singleton()->has_feature("mobile");

	// Body: 1.8 m tall (a bit under 2 blocks), origin at the feet.
	Ref<CapsuleShape3D> cap;
	cap.instantiate();
	cap->set_radius(0.35f);
	cap->set_height(1.8f);
	CollisionShape3D *cs = memnew(CollisionShape3D);
	cs->set_shape(cap);
	cs->set_position(Vector3(0, 0.9f, 0));
	add_child(cs);

	camera = memnew(Camera3D);
	camera->set_position(Vector3(0, 1.6f, 0));
	camera->set_far(450.0f);
	add_child(camera);
	camera->make_current();

	// HUD
	CanvasLayer *hud = memnew(CanvasLayer);
	add_child(hud);

	info = memnew(Label);
	info->set_position(Vector2(16, 12));
	info->add_theme_font_size_override("font_size", 20);
	hud->add_child(info);

	crosshair = memnew(Label);
	crosshair->set_text("+");
	crosshair->add_theme_font_size_override("font_size", 32);
	hud->add_child(crosshair);

	msg = memnew(Label);
	msg->set_size(Vector2(500, 40));
	msg->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	msg->add_theme_font_size_override("font_size", 30);
	msg->set_visible(false);
	hud->add_child(msg);

	// Health, hunger, thirst bars
	static const char *bar_names[3] = { "HEALTH", "HUNGER", "THIRST" };
	const Color bar_cols[3] = { Color(0.85f, 0.2f, 0.2f), Color(0.9f, 0.6f, 0.15f), Color(0.25f, 0.55f, 0.95f) };
	float bar_y = mobile ? 50.0f : 84.0f;
	for (int i = 0; i < 3; i++) {
		bar_bg[i] = memnew(ColorRect);
		bar_bg[i]->set_color(Color(0, 0, 0, 0.45f));
		bar_bg[i]->set_position(Vector2(16, bar_y + i * 24));
		bar_bg[i]->set_size(Vector2(220, 20));
		bar_bg[i]->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		hud->add_child(bar_bg[i]);

		bar_fill[i] = memnew(ColorRect);
		bar_fill[i]->set_color(bar_cols[i]);
		bar_fill[i]->set_size(Vector2(220, 20));
		bar_fill[i]->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		bar_bg[i]->add_child(bar_fill[i]);

		Label *l = memnew(Label);
		l->set_text(bar_names[i]);
		l->set_size(Vector2(220, 20));
		l->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		l->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
		l->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		l->add_theme_font_size_override("font_size", 14);
		bar_bg[i]->add_child(l);
	}

	// Bag screen background (shown only while the bag is open)
	panel = memnew(ColorRect);
	panel->set_color(Color(0.08f, 0.08f, 0.10f, 0.88f));
	panel->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	panel->set_visible(false);
	hud->add_child(panel);
	panel_title = memnew(Label);
	panel_title->set_text("BAG");
	panel_title->add_theme_font_size_override("font_size", 26);
	panel_title->set_visible(false);
	hud->add_child(panel_title);
	panel_hint = memnew(Label);
	panel_hint->set_text("Tap a slot, then another slot, to move or merge items");
	panel_hint->add_theme_font_size_override("font_size", 16);
	panel_hint->set_visible(false);
	hud->add_child(panel_hint);

	// NEW WORLD button (in the bag screen; needs two taps)
	nw_btn = memnew(ColorRect);
	nw_btn->set_color(Color(0.65f, 0.22f, 0.22f, 0.85f));
	nw_btn->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	nw_btn->set_visible(false);
	hud->add_child(nw_btn);
	nw_lbl = memnew(Label);
	nw_lbl->set_text("NEW WORLD");
	nw_lbl->set_anchors_preset(Control::PRESET_FULL_RECT);
	nw_lbl->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	nw_lbl->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	nw_lbl->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	nw_lbl->add_theme_font_size_override("font_size", 20);
	nw_btn->add_child(nw_lbl);

	// Slots: 0..8 hotbar (always shown), 9..35 bag
	for (int i = 0; i < SLOTS; i++) {
		slot_bg[i] = memnew(ColorRect);
		slot_bg[i]->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		hud->add_child(slot_bg[i]);

		slot_icon[i] = memnew(ColorRect);
		slot_icon[i]->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		slot_bg[i]->add_child(slot_icon[i]);

		slot_lbl[i] = memnew(Label);
		slot_lbl[i]->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
		slot_lbl[i]->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		slot_lbl[i]->add_theme_font_size_override("font_size", 16);
		slot_bg[i]->add_child(slot_lbl[i]);

		slot_nm[i] = memnew(Label);
		slot_nm[i]->set_position(Vector2(3, 2));
		slot_nm[i]->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		slot_nm[i]->add_theme_font_size_override("font_size", 15);
		slot_bg[i]->add_child(slot_nm[i]);
	}

	// Name of the item in hand
	held_lbl = memnew(Label);
	held_lbl->set_size(Vector2(300, 26));
	held_lbl->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	held_lbl->add_theme_font_size_override("font_size", 20);
	hud->add_child(held_lbl);

	// Crafting screen
	cr_panel = memnew(ColorRect);
	cr_panel->set_color(Color(0.08f, 0.08f, 0.10f, 0.93f));
	cr_panel->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	cr_panel->set_visible(false);
	hud->add_child(cr_panel);
	cr_title = memnew(Label);
	cr_title->add_theme_font_size_override("font_size", 24);
	cr_title->set_visible(false);
	hud->add_child(cr_title);
	cr_hint = memnew(Label);
	cr_hint->set_text("Tap a recipe to craft it");
	cr_hint->add_theme_font_size_override("font_size", 16);
	cr_hint->set_visible(false);
	hud->add_child(cr_hint);
	for (int r = 0; r < ROWS; r++) {
		cr_row[r] = memnew(ColorRect);
		cr_row[r]->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		cr_row[r]->set_visible(false);
		hud->add_child(cr_row[r]);

		cr_lbl[r] = memnew(Label);
		cr_lbl[r]->set_position(Vector2(12, 8));
		cr_lbl[r]->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		cr_lbl[r]->add_theme_font_size_override("font_size", 19);
		cr_row[r]->add_child(cr_lbl[r]);
	}
	static const char *nav_names[2] = { "< PREV", "NEXT >" };
	for (int i = 0; i < 2; i++) {
		cr_nav[i] = memnew(ColorRect);
		cr_nav[i]->set_color(Color(1, 1, 1, 0.22f));
		cr_nav[i]->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		cr_nav[i]->set_visible(false);
		hud->add_child(cr_nav[i]);

		Label *l = memnew(Label);
		l->set_text(nav_names[i]);
		l->set_anchors_preset(Control::PRESET_FULL_RECT);
		l->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		l->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
		l->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		l->add_theme_font_size_override("font_size", 22);
		cr_nav[i]->add_child(l);
	}

	// Touch buttons
	static const char *names[BUTTONS] = { "JUMP", "DIG", "PLACE", "NEXT", "DRINK", "BAG", "CRAFT" };
	for (int i = 0; i < BUTTONS; i++) {
		btn_bg[i] = memnew(ColorRect);
		btn_bg[i]->set_color(Color(1, 1, 1, 0.22f));
		btn_bg[i]->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		btn_bg[i]->set_visible(mobile);
		hud->add_child(btn_bg[i]);

		Label *l = memnew(Label);
		l->set_text(names[i]);
		l->set_anchors_preset(Control::PRESET_FULL_RECT);
		l->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		l->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
		l->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		l->add_theme_font_size_override("font_size", 26);
		btn_bg[i]->add_child(l);
	}

	if (!mobile) {
		Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_CAPTURED);
	}
}

void ExploPlayer::show_msg(const String &text, float secs) {
	msg->set_text(text);
	msg->set_visible(true);
	msg_t = secs;
}

void ExploPlayer::damage(float amount) {
	health -= amount;
	if (health <= 0.0f) die();
}

void ExploPlayer::die() {
	health = hunger = thirst = MAX_STAT;
	fall_speed = regen_t = starve_t = 0.0f;
	set_position(spawn);
	set_velocity(Vector3());
	show_msg("You died. Back at spawn.", 3.0f);
}

// Puts one item in the first stack with room (hotbar first), else in an empty slot.
bool ExploPlayer::add_item(uint8_t type) {
	for (int i = 0; i < SLOTS; i++) {
		if (slots[i].count > 0 && slots[i].type == type && slots[i].count < STACK) {
			slots[i].count++;
			return true;
		}
	}
	for (int i = 0; i < SLOTS; i++) {
		if (slots[i].count == 0) {
			slots[i].type = type;
			slots[i].count = 1;
			return true;
		}
	}
	return false;
}

void ExploPlayer::on_slot(int i) {
	if (moving < 0) {
		if (slots[i].count > 0) moving = i;
		return;
	}
	if (moving == i) {
		moving = -1;
		return;
	}
	Slot &a = slots[moving];
	Slot &b = slots[i];
	if (b.count > 0 && b.type == a.type) {
		int n = std::min(a.count, STACK - b.count);
		b.count += n;
		a.count -= n;
		if (a.count == 0) a.type = 0;
	} else {
		std::swap(a, b);
	}
	moving = -1;
}

void ExploPlayer::click_slot_at(const Vector2 &p, const Vector2 &vp) {
	if (newworld_rect(vp).has_point(p)) {
		press_new_world();
		return;
	}
	for (int i = 0; i < SLOTS; i++) {
		if (slot_rect(i, vp).has_point(p)) {
			on_slot(i);
			return;
		}
	}
}

void ExploPlayer::toggle_inventory() {
	if (craft_open) return;
	inv_open = !inv_open;
	nw_confirm = 0.0f;
	moving = -1;
	move_id = look_id = -1;
	move_vec = Vector2();
	if (!mobile) {
		Input::get_singleton()->set_mouse_mode(inv_open ? Input::MOUSE_MODE_VISIBLE : Input::MOUSE_MODE_CAPTURED);
	}
}

void ExploPlayer::refresh_ui(const Vector2 &vp) {
	Rect2 pr((vp.x - 680.0f) / 2.0f, vp.y / 2.0f - 190.0f, 680, 290);
	panel->set_visible(inv_open);
	panel->set_position(pr.position);
	panel->set_size(pr.size);
	panel_title->set_visible(inv_open);
	panel_title->set_position(pr.position + Vector2(20, 8));
	panel_hint->set_visible(inv_open);
	nw_btn->set_visible(inv_open);
	if (inv_open) {
		Rect2 nr = newworld_rect(vp);
		nw_btn->set_position(nr.position);
		nw_btn->set_size(nr.size);
		nw_lbl->set_text(nw_confirm > 0.0f ? "TAP AGAIN" : "NEW WORLD");
	}
	panel_hint->set_position(Vector2(pr.position.x + 20, vp.y / 2.0f + 82.0f));

	for (int i = 0; i < SLOTS; i++) {
		bool vis = i < HOTBAR || inv_open;
		slot_bg[i]->set_visible(vis);
		if (!vis) continue;

		Rect2 r = slot_rect(i, vp);
		slot_bg[i]->set_position(r.position);
		slot_bg[i]->set_size(r.size);
		Color c(0, 0, 0, 0.5f);
		if (i < HOTBAR && i == hot) c = Color(1.0f, 0.85f, 0.3f, 0.7f);
		if (i == moving) c = Color(0.4f, 1.0f, 0.5f, 0.7f);
		slot_bg[i]->set_color(c);

		const Slot &s = slots[i];
		bool has = s.count > 0;
		float inset = r.size.x * 0.18f;
		slot_icon[i]->set_visible(has);
		slot_icon[i]->set_position(Vector2(inset, inset));
		slot_icon[i]->set_size(r.size - Vector2(inset * 2, inset * 2));
		if (has) slot_icon[i]->set_color(Item::color(s.type));
		bool tagged = has && !Item::placeable(s.type);
		slot_nm[i]->set_visible(tagged);
		if (tagged) slot_nm[i]->set_text(Item::code(s.type));
		slot_lbl[i]->set_visible(s.count > 1);
		slot_lbl[i]->set_position(Vector2(r.size.x - 34, r.size.y - 24));
		slot_lbl[i]->set_size(Vector2(30, 20));
		if (s.count > 1) slot_lbl[i]->set_text(String::num_int64(s.count));
	}
}

void ExploPlayer::_process(double delta) {
	if (Engine::get_singleton()->is_editor_hint() || !info) return;
	float dt = (float)delta;
	Vector2 vp = get_viewport()->get_visible_rect().size;

	// Hunger and thirst fall slowly.
	hunger = std::max(0.0f, hunger - dt / 120.0f); // 20 -> 0 in 40 minutes
	thirst = std::max(0.0f, thirst - dt / 80.0f); // 20 -> 0 in about 27 minutes
	if (hunger <= 0.0f || thirst <= 0.0f) {
		starve_t += dt;
		if (starve_t >= 4.0f) {
			starve_t = 0.0f;
			damage(1.0f);
		}
	} else {
		starve_t = 0.0f;
	}
	if (hunger >= 14.0f && thirst >= 14.0f && health < MAX_STAT) {
		regen_t += dt;
		if (regen_t >= 4.0f) {
			regen_t = 0.0f;
			health = std::min(MAX_STAT, health + 1.0f);
		}
	} else {
		regen_t = 0.0f;
	}

	if (nw_confirm > 0.0f) nw_confirm = std::max(0.0f, nw_confirm - dt);

	if (msg_t > 0.0f) {
		msg_t -= dt;
		if (msg_t <= 0.0f) msg->set_visible(false);
	}

	// HUD
	info->set_text(mobile ? String("") : String("WASD move | Space jump/swim | Left click dig | Right click place | E drink | 1-9 or wheel hotbar | I bag | C craft | Esc free mouse"));
	crosshair->set_visible(!inv_open && !craft_open);
	crosshair->set_position(vp / 2 - Vector2(10, 22));
	msg->set_position(Vector2(vp.x / 2 - 250, vp.y / 2 + 110));

	float vals[3] = { health, hunger, thirst };
	for (int i = 0; i < 3; i++) {
		bar_fill[i]->set_size(Vector2(220.0f * vals[i] / MAX_STAT, 20));
	}

	refresh_ui(vp);
	refresh_craft(vp);

	held_lbl->set_position(Vector2(vp.x / 2.0f - 150.0f, vp.y - 108.0f));
	held_lbl->set_visible(!inv_open && !craft_open);
	held_lbl->set_text(slots[hot].count > 0 ? Item::name(slots[hot].type) : String("Hand"));

	if (mobile) {
		for (int i = 0; i < BUTTONS; i++) {
			Rect2 r = button_rect(i, vp);
			btn_bg[i]->set_position(r.position);
			btn_bg[i]->set_size(r.size);
			// While the bag is open only BAG is useful.
			bool ui = inv_open || craft_open;
			btn_bg[i]->set_visible(!ui || (inv_open && i == 5) || (craft_open && i == 6));
		}
	}
}

void ExploPlayer::_physics_process(double delta) {
	if (Engine::get_singleton()->is_editor_hint() || !world) return;
	Input *in = Input::get_singleton();

	Vector2 m;
	if (inv_open || craft_open) {
		// no walking while a menu is open
	} else if (mobile) {
		m = move_vec;
	} else {
		m.x = (float)in->is_physical_key_pressed(KEY_D) - (float)in->is_physical_key_pressed(KEY_A);
		m.y = (float)in->is_physical_key_pressed(KEY_S) - (float)in->is_physical_key_pressed(KEY_W);
		if (m.length() > 1.0f) m = m.normalized();
	}

	Vector3 dir = get_global_transform().basis.xform(Vector3(m.x, 0, m.y));
	Vector3 vel = get_velocity();
	Vector3 gp = get_global_position();
	bool in_water = world->get_block((int)std::floor(gp.x), (int)std::floor(gp.y + 0.9f), (int)std::floor(gp.z)) == VoxelWorld::WATER;
	// Lava: thick and deadly. Feet or chest in lava burns, and you can only crawl and swim up slowly.
	bool in_lava = world->get_block((int)std::floor(gp.x), (int)std::floor(gp.y + 0.2f), (int)std::floor(gp.z)) == VoxelWorld::LAVA ||
			world->get_block((int)std::floor(gp.x), (int)std::floor(gp.y + 0.9f), (int)std::floor(gp.z)) == VoxelWorld::LAVA;
	bool want_jump = !inv_open && !craft_open && (jump_queued || (!mobile && in->is_physical_key_pressed(KEY_SPACE)));
	const float gravity = 22.0f, jump_speed = 8.0f; // jump ~1.45 blocks
	float speed = in_lava ? 1.6f : (in_water ? 3.0f : 5.0f);
	vel.x = dir.x * speed;
	vel.z = dir.z * speed;
	if (in_lava) {
		vel.y -= 3.0f * (float)delta;
		if (vel.y < -1.5f) vel.y = -1.5f;
		if (want_jump) vel.y = 2.5f;
		damage(LAVA_DAMAGE * (float)delta);
		if (lava_msg <= 0.0f) {
			show_msg("Lava! Get out!", 1.5f);
			lava_msg = 2.0f;
		}
	} else if (in_water) {
		// Swimming: sink slowly, jump = swim up.
		vel.y -= 5.0f * (float)delta;
		if (vel.y < -3.0f) vel.y = -3.0f;
		if (want_jump) vel.y = 4.0f;
	} else {
		vel.y -= gravity * (float)delta;
		if (is_on_floor() && want_jump) vel.y = jump_speed;
	}
	// Climbing: walk into a tree trunk (or jump next to one) to go up it.
	bool climbing = false;
	if (!in_water && !in_lava) {
		auto trunk_at = [&](float px, float py, float pz) {
			return world->get_block((int)std::floor(px), (int)std::floor(py), (int)std::floor(pz)) == VoxelWorld::TRUNK;
		};
		bool touching = false;
		Vector3 hd(dir.x, 0, dir.z);
		if (hd.length() > 0.1f) {
			hd = hd.normalized();
			touching = trunk_at(gp.x + hd.x * 0.65f, gp.y + 0.6f, gp.z + hd.z * 0.65f) || trunk_at(gp.x + hd.x * 0.65f, gp.y + 1.4f, gp.z + hd.z * 0.65f);
		}
		if (!touching && want_jump) {
			touching = trunk_at(gp.x + 0.65f, gp.y + 0.8f, gp.z) || trunk_at(gp.x - 0.65f, gp.y + 0.8f, gp.z) || trunk_at(gp.x, gp.y + 0.8f, gp.z + 0.65f) || trunk_at(gp.x, gp.y + 0.8f, gp.z - 0.65f);
		}
		if (touching) {
			climbing = true;
			vel.y = 3.5f;
		}
	}
	jump_queued = false;
	if (lava_msg > 0.0f) lava_msg -= (float)delta;

	float vy_before = vel.y;
	set_velocity(vel);
	move_and_slide();

	// Fall damage: starts above about 4 blocks of falling.
	if (in_water || in_lava || climbing) {
		fall_speed = 0.0f;
	} else if (is_on_floor()) {
		if (fall_speed > 12.0f) damage((fall_speed - 12.0f) * 1.2f);
		fall_speed = 0.0f;
	} else if (-vy_before > fall_speed) {
		fall_speed = -vy_before;
	}

	// Fell out of the world: back to spawn.
	if (get_global_position().y < -20.0f) {
		set_position(spawn);
		set_velocity(Vector3());
		fall_speed = 0.0f;
	}
}

void ExploPlayer::rotate_look(const Vector2 &r) {
	yaw -= r.x;
	pitch -= r.y;
	if (pitch > 1.5f) pitch = 1.5f;
	if (pitch < -1.5f) pitch = -1.5f;
	set_rotation(Vector3(0, yaw, 0));
	camera->set_rotation(Vector3(pitch, 0, 0));
}

bool ExploPlayer::cast(Vector3i &hit, Vector3i &prev) const {
	Vector3 o = camera->get_global_position();
	Vector3 d = camera->get_global_transform().basis.xform(Vector3(0, 0, -1)).normalized();
	return world->raycast(o, d, 6.0f, hit, prev);
}

bool ExploPlayer::facing_water() const {
	Vector3 o = camera->get_global_position();
	Vector3 d = camera->get_global_transform().basis.xform(Vector3(0, 0, -1)).normalized();
	for (float t = 0.0f; t <= 4.0f; t += 0.25f) {
		Vector3 p = o + d * t;
		uint8_t b = world->get_block((int)std::floor(p.x), (int)std::floor(p.y), (int)std::floor(p.z));
		if (b == VoxelWorld::WATER) return true;
		if (VoxelWorld::is_solid(b)) return false;
	}
	return false;
}

void ExploPlayer::drink() {
	if (facing_water()) {
		thirst = std::min(MAX_STAT, thirst + 2.0f);
	}
}

// Digging needs the right tool for some blocks:
// trunks and logs need an axe, stone, limestone, sandstone and furnaces a wood pickaxe or better, coal and iron ore a stone pickaxe.
// Dirt, sand, gravel, mud and snow are dug by hand. Lava cannot be dug: it is a liquid.
void ExploPlayer::dig() {
	Vector3i hit, prev;
	if (!cast(hit, prev)) return;
	uint8_t b = world->get_block(hit.x, hit.y, hit.z);
	uint8_t held = slots[hot].count > 0 ? slots[hot].type : 0;
	int kind = Item::is_tool(held) ? Item::kind_of(held) : -1;
	int tier = Item::is_tool(held) ? Item::tier_of(held) : -1;

	switch (b) {
		case VoxelWorld::TRUNK:
			if (kind != Item::AXE) {
				show_msg("You need an axe to cut a tree", 1.8f);
				return;
			}
			fell_tree(hit);
			return;
		case VoxelWorld::LOG:
			if (kind != Item::AXE) {
				show_msg("You need an axe to cut a log", 1.8f);
				return;
			}
			break;
		case VoxelWorld::STONE:
		case VoxelWorld::LIMESTONE:
		case VoxelWorld::SANDSTONE:
		case VoxelWorld::FURNACE:
			if (kind != Item::PICK || tier < Item::T_WOOD) {
				show_msg("You need a wood pickaxe or better", 1.8f);
				return;
			}
			break;
		case VoxelWorld::COAL_ORE:
		case VoxelWorld::IRON_ORE:
			if (kind != Item::PICK || tier < Item::T_STONE) {
				show_msg("You need a stone pickaxe", 1.8f);
				return;
			}
			break;
		case VoxelWorld::LEAVES: {
			// Leaves drop sticks. Leaves high in the tree can drop a big stick (stick bundle).
			world->set_block(hit.x, hit.y, hit.z, VoxelWorld::AIR);
			int height = hit.y - world->terrain_height(hit.x, hit.z);
			uint32_t r = next_rand() % 100;
			uint8_t drop = 0;
			if (height >= 5 && r < 30) {
				drop = Item::BUNDLE;
			} else if (r < 50) {
				drop = Item::STICK;
			}
			if (drop != 0 && !add_item(drop)) show_msg("Bag is full", 1.5f);
			return;
		}
		default:
			break;
	}

	uint8_t drop = (b == VoxelWorld::COAL_ORE) ? Item::COAL : b;
	if (!add_item(drop)) {
		show_msg("Bag is full", 1.5f);
		return;
	}
	world->set_block(hit.x, hit.y, hit.z, VoxelWorld::AIR);
}

// The axe fells the whole tree: the trunk and the crown disappear and the trunk
// lies on the ground as logs, away from the player. An axe turns each log into an item.
void ExploPlayer::fell_tree(const Vector3i &hit) {
	int bx = hit.x, by = hit.y, bz = hit.z;
	while (world->get_block(bx, by - 1, bz) == VoxelWorld::TRUNK) by--;
	int top = by;
	while (world->get_block(bx, top + 1, bz) == VoxelWorld::TRUNK) top++;
	int n = top - by + 1;

	Vector3 f = get_global_transform().basis.xform(Vector3(0, 0, -1));
	int dx = 0, dz = 0;
	if (std::fabs(f.x) > std::fabs(f.z)) {
		dx = f.x > 0 ? 1 : -1;
	} else {
		dz = f.z > 0 ? 1 : -1;
	}

	world->begin_batch();
	for (int y = by; y <= top; y++) world->set_block(bx, y, bz, VoxelWorld::AIR);
	int leaves = 0;
	for (int y = top - 1; y <= top + 1; y++) {
		for (int ox = -2; ox <= 2; ox++) {
			for (int oz = -2; oz <= 2; oz++) {
				if (world->get_block(bx + ox, y, bz + oz) == VoxelWorld::LEAVES) {
					world->set_block(bx + ox, y, bz + oz, VoxelWorld::AIR);
					leaves++;
				}
			}
		}
	}
	int lost = 0;
	for (int i = 1; i <= n; i++) {
		int x = bx + dx * i, z = bz + dz * i, y = by;
		while (y > 1 && !VoxelWorld::is_solid(world->get_block(x, y - 1, z))) y--;
		if (world->get_block(x, y, z) == VoxelWorld::AIR) {
			world->set_block(x, y, z, VoxelWorld::LOG);
		} else {
			lost++; // no room to lie down: the log goes straight to the bag
		}
	}
	world->end_batch();

	for (int i = 0; i < lost; i++) add_item(VoxelWorld::LOG);
	int sticks = std::min(4, leaves / 6);
	for (int i = 0; i < sticks; i++) add_item(Item::STICK);
	show_msg("Timber! The tree fell", 1.8f);
}

// Placing uses the block in the selected hotbar slot.
void ExploPlayer::place() {
	Slot &s = slots[hot];
	if (s.count <= 0 || !Item::placeable(s.type)) return;
	Vector3i hit, prev;
	if (!cast(hit, prev)) return;
	// Do not place a block inside the player.
	AABB body(get_global_position() + Vector3(-0.35f, 0, -0.35f), Vector3(0.7f, 1.8f, 0.7f));
	AABB cell(Vector3(prev.x, prev.y, prev.z), Vector3(1, 1, 1));
	if (body.intersects(cell)) return;
	world->set_block(prev.x, prev.y, prev.z, s.type);
	s.count--;
	if (s.count == 0) s.type = 0;
}

void ExploPlayer::do_button(int i) {
	switch (i) {
		case 0: jump_queued = true; break;
		case 1: dig(); break;
		case 2: place(); break;
		case 3: hot = (hot + 1) % HOTBAR; break;
		case 4: drink(); break;
		case 5: toggle_inventory(); break;
		default: toggle_craft(); break;
	}
}

void ExploPlayer::_unhandled_input(const Ref<InputEvent> &e) {
	if (Engine::get_singleton()->is_editor_hint() || !camera) return;
	Vector2 vp = get_viewport()->get_visible_rect().size;

	if (mobile) {
		// Left 40% of the screen: move stick. Right side: drag to look. Buttons on the right.
		Ref<InputEventScreenTouch> st = e;
		if (st.is_valid()) {
			int id = st->get_index();
			Vector2 p = st->get_position();
			if (st->is_pressed()) {
				if (craft_open) {
					if (button_rect(6, vp).has_point(p)) {
						toggle_craft();
					} else {
						click_craft_at(p, vp);
					}
					return;
				}
				if (inv_open) {
					if (button_rect(5, vp).has_point(p)) {
						toggle_inventory();
					} else {
						click_slot_at(p, vp);
					}
					return;
				}
				for (int i = 0; i < HOTBAR; i++) {
					if (slot_rect(i, vp).has_point(p)) {
						hot = i;
						return;
					}
				}
				for (int i = 0; i < BUTTONS; i++) {
					if (button_rect(i, vp).has_point(p)) {
						do_button(i);
						return;
					}
				}
				if (p.x < vp.x * 0.4f && move_id < 0) {
					move_id = id;
					move_origin = p;
					move_vec = Vector2();
				} else if (p.x >= vp.x * 0.4f && look_id < 0) {
					look_id = id;
				}
			} else {
				if (id == move_id) {
					move_id = -1;
					move_vec = Vector2();
				}
				if (id == look_id) look_id = -1;
			}
			return;
		}
		Ref<InputEventScreenDrag> sd = e;
		if (sd.is_valid() && !inv_open && !craft_open) {
			int id = sd->get_index();
			if (id == move_id) {
				move_vec = ((sd->get_position() - move_origin) / 90.0f).limit_length(1.0f);
			} else if (id == look_id) {
				rotate_look(sd->get_relative() * 0.004f);
			}
		}
		return;
	}

	// PC
	Input *in = Input::get_singleton();

	if (craft_open) {
		Ref<InputEventMouseButton> cmb = e;
		if (cmb.is_valid() && cmb->is_pressed() && cmb->get_button_index() == MOUSE_BUTTON_LEFT) {
			click_craft_at(cmb->get_position(), vp);
			return;
		}
		Ref<InputEventKey> ck = e;
		if (ck.is_valid() && ck->is_pressed() && !ck->is_echo()) {
			if (ck->get_keycode() == KEY_C || ck->get_keycode() == KEY_ESCAPE) toggle_craft();
		}
		return;
	}

	if (inv_open) {
		Ref<InputEventMouseButton> mb = e;
		if (mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MOUSE_BUTTON_LEFT) {
			click_slot_at(mb->get_position(), vp);
			return;
		}
		Ref<InputEventKey> k = e;
		if (k.is_valid() && k->is_pressed() && !k->is_echo()) {
			if (k->get_keycode() == KEY_I || k->get_keycode() == KEY_ESCAPE) toggle_inventory();
		}
		return;
	}

	Ref<InputEventMouseMotion> mm = e;
	if (mm.is_valid() && in->get_mouse_mode() == Input::MOUSE_MODE_CAPTURED) {
		rotate_look(mm->get_relative() * 0.0025f);
		return;
	}
	Ref<InputEventMouseButton> mb = e;
	if (mb.is_valid() && mb->is_pressed()) {
		if (in->get_mouse_mode() != Input::MOUSE_MODE_CAPTURED) {
			in->set_mouse_mode(Input::MOUSE_MODE_CAPTURED);
			return;
		}
		switch (mb->get_button_index()) {
			case MOUSE_BUTTON_LEFT: dig(); break;
			case MOUSE_BUTTON_RIGHT: place(); break;
			case MOUSE_BUTTON_WHEEL_UP: hot = (hot + HOTBAR - 1) % HOTBAR; break;
			case MOUSE_BUTTON_WHEEL_DOWN: hot = (hot + 1) % HOTBAR; break;
			default: break;
		}
		return;
	}
	Ref<InputEventKey> k = e;
	if (k.is_valid() && k->is_pressed() && !k->is_echo()) {
		int kc = (int)k->get_keycode();
		if (kc >= (int)KEY_1 && kc <= (int)KEY_9) hot = kc - (int)KEY_1;
		if (k->get_keycode() == KEY_ESCAPE) in->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
		if (k->get_keycode() == KEY_Q) hot = (hot + 1) % HOTBAR;
		if (k->get_keycode() == KEY_E) drink();
		if (k->get_keycode() == KEY_I) toggle_inventory();
		if (k->get_keycode() == KEY_C) toggle_craft();
	}
}

// ---------- crafting ----------

uint32_t ExploPlayer::next_rand() {
	rng = rng * 1664525u + 1013904223u;
	return rng >> 8;
}

int ExploPlayer::count_item(uint8_t type) const {
	int n = 0;
	for (int i = 0; i < SLOTS; i++) {
		if (slots[i].count > 0 && slots[i].type == type) n += slots[i].count;
	}
	return n;
}

// Removes n items of a type (the caller checked that they exist). Takes from the bag first.
bool ExploPlayer::take_item(uint8_t type, int n) {
	for (int i = SLOTS - 1; i >= 0 && n > 0; i--) {
		if (slots[i].count > 0 && slots[i].type == type) {
			int t = std::min(n, slots[i].count);
			slots[i].count -= t;
			n -= t;
			if (slots[i].count == 0) slots[i].type = 0;
		}
	}
	return n == 0;
}

// A crafting table or furnace counts when it is within 4 blocks.
void ExploPlayer::scan_stations() {
	stations = 1;
	if (!world) return;
	Vector3 p = get_global_position();
	int px = (int)std::floor(p.x), py = (int)std::floor(p.y), pz = (int)std::floor(p.z);
	for (int y = py - 2; y <= py + 3; y++) {
		for (int z = pz - 4; z <= pz + 4; z++) {
			for (int x = px - 4; x <= px + 4; x++) {
				uint8_t b = world->get_block(x, y, z);
				if (b == VoxelWorld::TABLE) stations |= 2;
				if (b == VoxelWorld::FURNACE) stations |= 4;
			}
		}
	}
}

bool ExploPlayer::can_craft(int idx) const {
	const Item::Recipe &r = Item::RECIPES[idx];
	if (!(stations & (1 << r.station))) return false;
	for (int k = 0; k < 3; k++) {
		if (r.in[k] != 0 && count_item(r.in[k]) < r.n[k]) return false;
	}
	return true;
}

void ExploPlayer::craft(int idx) {
	if (idx < 0 || idx >= Item::RECIPE_COUNT) return;
	const Item::Recipe &r = Item::RECIPES[idx];
	if (!(stations & (1 << r.station))) {
		show_msg(r.station == 1 ? "Stand near a crafting table" : "Stand near a furnace", 1.8f);
		return;
	}
	if (!can_craft(idx)) {
		show_msg("Not enough items", 1.5f);
		return;
	}
	Slot backup[SLOTS];
	std::copy(slots, slots + SLOTS, backup);
	for (int k = 0; k < 3; k++) {
		if (r.in[k] != 0) take_item(r.in[k], r.n[k]);
	}
	bool ok = true;
	for (int i = 0; i < r.out_n; i++) {
		if (!add_item(r.out)) {
			ok = false;
			break;
		}
	}
	if (!ok) {
		std::copy(backup, backup + SLOTS, slots);
		show_msg("Bag is full", 1.5f);
		return;
	}
	show_msg(String("Made ") + Item::name(r.out), 1.2f);
}

void ExploPlayer::toggle_craft() {
	if (inv_open) return;
	craft_open = !craft_open;
	craft_page = 0;
	move_id = look_id = -1;
	move_vec = Vector2();
	if (craft_open) scan_stations();
	if (!mobile) {
		Input::get_singleton()->set_mouse_mode(craft_open ? Input::MOUSE_MODE_VISIBLE : Input::MOUSE_MODE_CAPTURED);
	}
}

void ExploPlayer::click_craft_at(const Vector2 &p, const Vector2 &vp) {
	int pages = (Item::RECIPE_COUNT + ROWS - 1) / ROWS;
	for (int r = 0; r < ROWS; r++) {
		int idx = craft_page * ROWS + r;
		if (idx < Item::RECIPE_COUNT && craft_row_rect(r, vp).has_point(p)) {
			craft(idx);
			return;
		}
	}
	if (craft_nav_rect(0, vp).has_point(p) && craft_page > 0) craft_page--;
	if (craft_nav_rect(1, vp).has_point(p) && craft_page < pages - 1) craft_page++;
}

void ExploPlayer::refresh_craft(const Vector2 &vp) {
	cr_panel->set_visible(craft_open);
	cr_title->set_visible(craft_open);
	cr_hint->set_visible(craft_open);
	for (int i = 0; i < 2; i++) cr_nav[i]->set_visible(craft_open);
	if (!craft_open) {
		for (int r = 0; r < ROWS; r++) cr_row[r]->set_visible(false);
		return;
	}
	scan_stations();
	int pages = (Item::RECIPE_COUNT + ROWS - 1) / ROWS;

	Rect2 pr = craft_panel_rect(vp);
	cr_panel->set_position(pr.position);
	cr_panel->set_size(pr.size);
	String title = String("CRAFTING   page ") + String::num_int64(craft_page + 1) + String("/") + String::num_int64(pages);
	title += String((stations & 2) ? "   table: yes" : "   table: no");
	title += String((stations & 4) ? "   furnace: yes" : "   furnace: no");
	cr_title->set_text(title);
	cr_title->set_position(pr.position + Vector2(20, 10));
	cr_hint->set_position(Vector2(pr.position.x + 200, pr.position.y + 448));
	for (int i = 0; i < 2; i++) {
		Rect2 nr = craft_nav_rect(i, vp);
		cr_nav[i]->set_position(nr.position);
		cr_nav[i]->set_size(nr.size);
	}

	for (int r = 0; r < ROWS; r++) {
		int idx = craft_page * ROWS + r;
		bool vis = idx < Item::RECIPE_COUNT;
		cr_row[r]->set_visible(vis);
		if (!vis) continue;
		Rect2 rr = craft_row_rect(r, vp);
		cr_row[r]->set_position(rr.position);
		cr_row[r]->set_size(rr.size);
		cr_row[r]->set_color(can_craft(idx) ? Color(0.20f, 0.52f, 0.25f, 0.85f) : Color(0.25f, 0.25f, 0.29f, 0.85f));

		const Item::Recipe &rc = Item::RECIPES[idx];
		String t = String::num_int64(rc.out_n) + String("x ") + Item::name(rc.out) + String("   <-   ");
		for (int k = 0; k < 3; k++) {
			if (rc.in[k] == 0) continue;
			if (k > 0) t += String(" + ");
			t += String::num_int64(rc.n[k]) + String("x ") + Item::name(rc.in[k]);
		}
		if (rc.station == 1) t += String("   [table]");
		if (rc.station == 2) t += String("   [furnace]");
		cr_lbl[r]->set_text(t);
	}
}

// ---------- saving ----------

void ExploPlayer::press_new_world() {
	if (nw_confirm > 0.0f) {
		nw_confirm = 0.0f;
		new_world_req = true;
	} else {
		nw_confirm = 4.0f; // tap again within 4 seconds
	}
}

// 36 bytes of state + 36 slots x 5 bytes = 216 bytes (the game checks this size).
void ExploPlayer::save_state(const Ref<FileAccess> &f) const {
	Vector3 p = get_position();
	f->store_float(p.x);
	f->store_float(p.y);
	f->store_float(p.z);
	f->store_float(yaw);
	f->store_float(pitch);
	f->store_float(health);
	f->store_float(hunger);
	f->store_float(thirst);
	f->store_32((uint32_t)hot);
	for (int i = 0; i < SLOTS; i++) {
		f->store_8(slots[i].type);
		f->store_32((uint32_t)slots[i].count);
	}
}

void ExploPlayer::load_state(const Ref<FileAccess> &f) {
	Vector3 p;
	p.x = f->get_float();
	p.y = f->get_float();
	p.z = f->get_float();
	yaw = f->get_float();
	pitch = f->get_float();
	health = f->get_float();
	hunger = f->get_float();
	thirst = f->get_float();
	hot = (int)f->get_32();
	if (hot < 0 || hot >= HOTBAR) hot = 0;
	for (int i = 0; i < SLOTS; i++) {
		slots[i].type = f->get_8();
		int c = (int)f->get_32();
		slots[i].count = (c < 0 || c > STACK) ? 0 : c;
		if (slots[i].count == 0) slots[i].type = 0;
	}
	// keep every value sane, so a damaged save cannot break the game
	if (!(p.y > -20.0f && p.y < 1000.0f)) p = spawn;
	if (!(health > 0.0f)) health = MAX_STAT;
	health = std::min(health, MAX_STAT);
	hunger = std::max(0.0f, std::min(hunger, MAX_STAT));
	thirst = std::max(0.0f, std::min(thirst, MAX_STAT));
	if (!(pitch > -1.5f && pitch < 1.5f)) pitch = 0.0f;
	set_position(p);
	set_velocity(Vector3());
	fall_speed = 0.0f;
	set_rotation(Vector3(0, yaw, 0));
	camera->set_rotation(Vector3(pitch, 0, 0));
}

// A new world: empty bag, full stats, back at the spawn point.
void ExploPlayer::reset_new(const Vector3 &p) {
	if (inv_open) toggle_inventory();
	if (craft_open) toggle_craft();
	for (int i = 0; i < SLOTS; i++) slots[i] = Slot();
	hot = 0;
	moving = -1;
	health = hunger = thirst = MAX_STAT;
	fall_speed = regen_t = starve_t = 0.0f;
	yaw = pitch = 0.0f;
	set_spawn(p);
	set_velocity(Vector3());
	set_rotation(Vector3(0, 0, 0));
	camera->set_rotation(Vector3(0, 0, 0));
	show_msg("New world", 2.5f);
}
