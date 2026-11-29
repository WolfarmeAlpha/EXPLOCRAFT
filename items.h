#pragma once

#include "voxel_world.h"

#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdint>

// Items that are not blocks, tool tiers, and the crafting recipes.
// Item ids below 20 are the VoxelWorld blocks (the placeable ones can be carried).
namespace Item {

constexpr uint8_t STICK = 20, BUNDLE = 21, COAL = 22, INGOT = 23;
constexpr uint8_t TOOL0 = 30; // 3 tiers x 5 kinds: 30..44

enum Kind { AXE = 0, PICK, SWORD, HOE, SHOVEL };
enum Tier { T_STICK = 0, T_WOOD, T_STONE };

constexpr uint8_t tool(int tier, int kind) { return (uint8_t)(TOOL0 + tier * 5 + kind); }
inline bool is_tool(uint8_t t) { return t >= TOOL0 && t < TOOL0 + 15; }
inline int tier_of(uint8_t t) { return (t - TOOL0) / 5; }
inline int kind_of(uint8_t t) { return (t - TOOL0) % 5; }

// Blocks the player can carry and place (a standing trunk, water and lava cannot be carried).
inline bool placeable(uint8_t t) {
	return t >= 1 && t < VoxelWorld::BLOCK_COUNT && t != VoxelWorld::WATER && t != VoxelWorld::TRUNK && t != VoxelWorld::LAVA;
}

inline godot::String name(uint8_t t) {
	using godot::String;
	if (is_tool(t)) {
		static const char *T[3] = { "Stick", "Wood", "Stone" };
		static const char *K[5] = { "axe", "pickaxe", "sword", "hoe", "shovel" };
		return String(T[tier_of(t)]) + String(" ") + String(K[kind_of(t)]);
	}
	switch (t) {
		case STICK: return String("Stick");
		case BUNDLE: return String("Stick bundle");
		case COAL: return String("Coal");
		case INGOT: return String("Iron ingot");
		default: return String(VoxelWorld::block_name(t));
	}
}

// Two-letter tag drawn on slots of items that are not blocks.
inline godot::String code(uint8_t t) {
	using godot::String;
	if (is_tool(t)) {
		static const char *K[5] = { "AX", "PK", "SW", "HO", "SH" };
		return String(K[kind_of(t)]);
	}
	switch (t) {
		case STICK: return String("st");
		case BUNDLE: return String("bn");
		case COAL: return String("co");
		case INGOT: return String("Fe");
		default: return String("");
	}
}

inline godot::Color color(uint8_t t) {
	using godot::Color;
	if (is_tool(t)) {
		static const Color TC[3] = { Color(0.70f, 0.55f, 0.32f), Color(0.80f, 0.62f, 0.36f), Color(0.58f, 0.58f, 0.62f) };
		return TC[tier_of(t)];
	}
	switch (t) {
		case STICK: return Color(0.62f, 0.45f, 0.24f);
		case BUNDLE: return Color(0.48f, 0.32f, 0.14f);
		case COAL: return Color(0.08f, 0.08f, 0.10f);
		case INGOT: return Color(0.86f, 0.86f, 0.90f);
		default: return VoxelWorld::block_color(t);
	}
}

// station: 0 = by hand, 1 = near a crafting table, 2 = near a furnace
struct Recipe {
	const char *name;
	int station;
	uint8_t in[3];
	uint8_t n[3];
	uint8_t out;
	int out_n;
};

inline constexpr Recipe RECIPES[] = {
	// by hand
	{ "Stick bundle", 0, { STICK, 0, 0 }, { 4, 0, 0 }, BUNDLE, 1 },
	{ "Wood", 0, { VoxelWorld::LOG, 0, 0 }, { 1, 0, 0 }, VoxelWorld::WOOD, 4 },
	{ "Crafting table", 0, { VoxelWorld::WOOD, 0, 0 }, { 4, 0, 0 }, VoxelWorld::TABLE, 1 },
	{ "Stick axe", 0, { BUNDLE, STICK, 0 }, { 3, 2, 0 }, tool(T_STICK, AXE), 1 },
	{ "Stick pickaxe", 0, { BUNDLE, STICK, 0 }, { 3, 2, 0 }, tool(T_STICK, PICK), 1 },
	{ "Stick sword", 0, { BUNDLE, STICK, 0 }, { 2, 2, 0 }, tool(T_STICK, SWORD), 1 },
	{ "Stick hoe", 0, { BUNDLE, STICK, 0 }, { 2, 2, 0 }, tool(T_STICK, HOE), 1 },
	{ "Stick shovel", 0, { BUNDLE, STICK, 0 }, { 1, 2, 0 }, tool(T_STICK, SHOVEL), 1 },
	// crafting table: wood tools (can mine stone)
	{ "Wood axe", 1, { VoxelWorld::WOOD, STICK, 0 }, { 3, 2, 0 }, tool(T_WOOD, AXE), 1 },
	{ "Wood pickaxe", 1, { VoxelWorld::WOOD, STICK, 0 }, { 3, 2, 0 }, tool(T_WOOD, PICK), 1 },
	{ "Wood sword", 1, { VoxelWorld::WOOD, STICK, 0 }, { 2, 2, 0 }, tool(T_WOOD, SWORD), 1 },
	{ "Wood hoe", 1, { VoxelWorld::WOOD, STICK, 0 }, { 2, 2, 0 }, tool(T_WOOD, HOE), 1 },
	{ "Wood shovel", 1, { VoxelWorld::WOOD, STICK, 0 }, { 1, 2, 0 }, tool(T_WOOD, SHOVEL), 1 },
	// crafting table: stone tools (can mine coal and iron ore)
	{ "Stone axe", 1, { VoxelWorld::STONE, STICK, 0 }, { 3, 2, 0 }, tool(T_STONE, AXE), 1 },
	{ "Stone pickaxe", 1, { VoxelWorld::STONE, STICK, 0 }, { 3, 2, 0 }, tool(T_STONE, PICK), 1 },
	{ "Stone sword", 1, { VoxelWorld::STONE, STICK, 0 }, { 2, 2, 0 }, tool(T_STONE, SWORD), 1 },
	{ "Stone hoe", 1, { VoxelWorld::STONE, STICK, 0 }, { 2, 2, 0 }, tool(T_STONE, HOE), 1 },
	{ "Stone shovel", 1, { VoxelWorld::STONE, STICK, 0 }, { 1, 2, 0 }, tool(T_STONE, SHOVEL), 1 },
	// furnace
	{ "Furnace", 1, { VoxelWorld::STONE, 0, 0 }, { 8, 0, 0 }, VoxelWorld::FURNACE, 1 },
	{ "Iron ingot", 2, { VoxelWorld::IRON_ORE, COAL, 0 }, { 1, 1, 0 }, INGOT, 1 },
};
inline constexpr int RECIPE_COUNT = (int)(sizeof(RECIPES) / sizeof(RECIPES[0]));

} // namespace Item
