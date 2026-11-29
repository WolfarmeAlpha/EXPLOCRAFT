#pragma once

// EXPLOCRAFT world generation, step 8: biomes, rivers, lakes, caves and lava.
// Pure C++ with no Godot types, so it can be tested on its own and gives the same
// result on every device for the same seed and generation version.
//
// Inputs from the game: `val` (land/sea field with the big landmass) and `hill` (hill noise),
// both one float per column. Everything else is made here from the seed.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace wg {

// Same ids as VoxelWorld::Block (voxel_world.cpp checks this with static_assert).
enum Block : uint8_t {
	AIR = 0, GRASS, DIRT, STONE, SAND, WOOD, LEAVES, WATER, TRUNK, LOG, COAL_ORE, IRON_ORE, TABLE, FURNACE,
	SNOW, SANDSTONE, MUD, LIMESTONE, LAVA, GRAVEL
};

enum Biome : uint8_t { B_PLAINS = 0, B_FOREST, B_HILLS, B_DESERT, B_WETLAND };
enum Water : uint8_t { W_NONE = 0, W_RIVER, W_LAKE, W_POND };

constexpr int LAVA_Y = 7; // caves at or below this height are filled with lava

// ---------- small deterministic noise (integer hash, so the same on every device) ----------

inline uint32_t hash3(int x, int z, int seed) {
	uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)z * 19349663u ^ (uint32_t)seed * 83492791u;
	h ^= h >> 13;
	h *= 0x5bd1e995u;
	h ^= h >> 15;
	return h;
}

inline uint32_t ihash(int x, int y, int z, uint32_t s) {
	uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u ^ (s * 2654435761u);
	h ^= h >> 13;
	h *= 0x5bd1e995u;
	h ^= h >> 15;
	return h;
}

// -1..1
inline float hval(int x, int y, int z, uint32_t s) {
	return (float)(ihash(x, y, z, s) & 0xFFFFFFu) / 8388607.5f - 1.0f;
}

inline float fade(float t) { return t * t * (3.0f - 2.0f * t); }

inline float vnoise(float x, float y, float z, uint32_t s) {
	int x0 = (int)std::floor(x), y0 = (int)std::floor(y), z0 = (int)std::floor(z);
	float fx = fade(x - x0), fy = fade(y - y0), fz = fade(z - z0);
	auto L = [](float a, float b, float t) { return a + (b - a) * t; };
	float c00 = L(hval(x0, y0, z0, s), hval(x0 + 1, y0, z0, s), fx);
	float c10 = L(hval(x0, y0 + 1, z0, s), hval(x0 + 1, y0 + 1, z0, s), fx);
	float c01 = L(hval(x0, y0, z0 + 1, s), hval(x0 + 1, y0, z0 + 1, s), fx);
	float c11 = L(hval(x0, y0 + 1, z0 + 1, s), hval(x0 + 1, y0 + 1, z0 + 1, s), fx);
	return L(L(c00, c10, fy), L(c01, c11, fy), fz);
}

inline float fbm(float x, float y, float z, uint32_t s, int oct) {
	float a = 1.0f, sum = 0.0f, norm = 0.0f, f = 1.0f;
	for (int o = 0; o < oct; o++) {
		sum += a * vnoise(x * f, y * f, z * f, s + (uint32_t)o * 131u);
		norm += a;
		a *= 0.5f;
		f *= 2.0f;
	}
	return sum / norm;
}

inline float smoothstep(float a, float b, float x) {
	float t = std::min(1.0f, std::max(0.0f, (x - a) / (b - a)));
	return t * t * (3.0f - 2.0f * t);
}

// Rank 0..1 of each masked value among the masked values (so thresholds do not depend on noise strength).
inline void rank_fill(const std::vector<float> &v, const std::vector<char> &mask, std::vector<float> &out) {
	std::vector<float> s;
	s.reserve(v.size());
	for (size_t i = 0; i < v.size(); i++) {
		if (mask[i]) s.push_back(v[i]);
	}
	std::sort(s.begin(), s.end());
	out.assign(v.size(), 0.5f);
	if (s.empty()) return;
	for (size_t i = 0; i < v.size(); i++) {
		if (!mask[i]) continue;
		size_t p = (size_t)(std::lower_bound(s.begin(), s.end(), v[i]) - s.begin());
		out[i] = (float)p / (float)s.size();
	}
}

struct Out {
	std::vector<uint8_t> blocks;
	std::vector<int> ground; // terrain top height per column (before trees); the bed for rivers and the sea floor
	std::vector<std::array<int, 3>> trees; // trunk base cells x, h, z
	std::vector<uint8_t> biome; // per column, for tests and later steps
	std::vector<uint8_t> water; // per column: W_NONE, W_RIVER, W_LAKE, W_POND
	int entrances = 0; // cave mouths opened to the surface
};

inline void generate(int seed, int SX, int SY, int SZ, int SEA, std::vector<float> val, const std::vector<float> &hill, Out &out) {
	const int N = SX * SZ;
	auto idx3 = [&](int x, int y, int z) { return (y * SZ + z) * SX + x; };
	const uint32_t S = (uint32_t)seed;

	// ---- 1. Sea level for exactly 1/4 land (the first guess, before rivers and ponds are cut) ----
	auto quant = [&](const std::vector<float> &v) {
		std::vector<float> s(v);
		size_t k = (size_t)N * 3 / 4;
		std::nth_element(s.begin(), s.begin() + k, s.end());
		return s[k];
	};
	const std::vector<float> val0(val);
	const float thr0 = quant(val0);

	// ---- 2. Climate fields, turned into ranks among land columns ----
	std::vector<float> f_temp(N), f_moist(N), f_hill(N), f_mtn(N), f_ridge(N);
	std::vector<char> land0(N);
	for (int z = 0; z < SZ; z++) {
		for (int x = 0; x < SX; x++) {
			int i = z * SX + x;
			float jit = 0.12f * vnoise(x * 0.15f, 0, z * 0.15f, S + 777u); // ragged, natural borders
			f_temp[i] = fbm(x * 0.021f, 0, z * 0.021f, S + 301u, 3) + jit;
			f_moist[i] = fbm(x * 0.021f, 0, z * 0.021f, S + 302u, 3) + 0.8f * jit;
			f_hill[i] = fbm(x * 0.026f, 0, z * 0.026f, S + 303u, 3) + 0.8f * jit;
			f_mtn[i] = fbm(x * 0.020f, 0, z * 0.020f, S + 304u, 3);
			f_ridge[i] = fbm(x * 0.045f, 0, z * 0.045f, S + 305u, 2);
			land0[i] = (val0[i] - thr0) >= 0.0f;
		}
	}
	std::vector<float> tR, mR, hR, mtR;
	rank_fill(f_temp, land0, tR);
	rank_fill(f_moist, land0, mR);
	rank_fill(f_hill, land0, hR);
	rank_fill(f_mtn, land0, mtR);

	// ---- 3. Terrain height: coast, hills, mountains, flat wetland ----
	auto wet_weight = [&](int i, float diff) {
		return smoothstep(0.68f, 0.78f, mR[i]) * (1.0f - smoothstep(0.10f, 0.22f, diff));
	};
	auto height_of = [&](int i, float diff) -> int {
		if (diff < 0) {
			int h = SEA - 3 - (int)(-diff * 26.0f);
			return std::max(2, std::min(h, SEA - 3));
		}
		float hillw = smoothstep(0.55f, 0.80f, hR[i]);
		float amp = 1.5f + 2.5f * smoothstep(0.35f, 0.50f, mR[i]) + 14.0f * hillw;
		float roll = hill[i] * amp * std::min(1.0f, diff * 6.0f);
		float ridged = 1.0f - std::min(1.0f, std::fabs(f_ridge[i]) * 2.5f);
		float mtn = smoothstep(0.76f, 0.94f, mtR[i]) * (0.45f + 0.55f * ridged) * 24.0f * std::min(1.0f, diff * 3.0f);
		float h = (float)(SEA + 1) + diff * 12.0f + roll + mtn;
		float ww = wet_weight(i, diff);
		h = h + (std::min(h, (float)(SEA + 2)) - h) * ww; // wetland is low and flat
		int hi = (int)h;
		return std::max(SEA + 1, std::min(hi, SY - 5));
	};

	std::vector<int> H0(N);
	std::vector<uint8_t> bio(N, B_PLAINS);
	for (int i = 0; i < N; i++) {
		float diff = val0[i] - thr0;
		H0[i] = height_of(i, diff);
		if (diff < 0) continue;
		if (tR[i] > 0.68f && mR[i] < 0.45f) bio[i] = B_DESERT;
		else if (wet_weight(i, diff) > 0.5f) bio[i] = B_WETLAND;
		else if (hR[i] > 0.70f) bio[i] = B_HILLS;
		else if (mR[i] > 0.42f) bio[i] = B_FOREST;
		else bio[i] = B_PLAINS;
	}

	// ---- 4. Water bodies: ponds in wetland, rivers from the hills to the sea, lakes in dips ----
	std::vector<int> rl(N, 0); // water surface level of a river, lake or pond column (0 = none)
	std::vector<uint8_t> rk(N, W_NONE);
	std::vector<int> lev(N, 0); // banks are raised to at least this height
	std::vector<int> owner(N, -1); // which river cut this column (ponds have none)

	{
		std::vector<float> f_pond(N);
		std::vector<char> wetmask(N);
		for (int z = 0; z < SZ; z++) {
			for (int x = 0; x < SX; x++) {
				int i = z * SX + x;
				f_pond[i] = fbm(x * 0.09f, 0, z * 0.09f, S + 306u, 2);
				wetmask[i] = bio[i] == B_WETLAND;
			}
		}
		std::vector<float> pR;
		rank_fill(f_pond, wetmask, pR);
		for (int i = 0; i < N; i++) {
			if (wetmask[i] && pR[i] > 0.78f) {
				rl[i] = SEA;
				rk[i] = W_POND;
			}
		}
	}

	auto carve_disc = [&](int cx, int cz, float r, int L, uint8_t kind, int rid) {
		int R = (int)std::ceil(r + 1.7f);
		for (int dz = -R; dz <= R; dz++) {
			for (int dx = -R; dx <= R; dx++) {
				int x = cx + dx, z = cz + dz;
				if (x < 1 || z < 1 || x >= SX - 1 || z >= SZ - 1) continue;
				int i = z * SX + x;
				if (val0[i] < thr0) continue; // the sea stays the sea
				float d2 = (float)(dx * dx + dz * dz);
				if (d2 <= r * r) {
					if (rl[i] == 0) {
						rl[i] = L;
						rk[i] = kind;
						owner[i] = rid;
					}
				} else if (d2 <= (r + 1.7f) * (r + 1.7f)) {
					lev[i] = std::max(lev[i], L + 1);
				}
			}
		}
	};

	{
		// Sources: the highest land first, spread apart.
		std::vector<int> cand;
		for (int t = 0; t < 1500; t++) {
			int i = (int)(ihash(t, 0, 0, S + 900u) % (uint32_t)N);
			int x = i % SX, z = i / SX;
			if (x < 6 || z < 6 || x >= SX - 6 || z >= SZ - 6) continue;
			if (val0[i] < thr0 || rk[i] != W_NONE) continue;
			cand.push_back(i);
		}
		std::stable_sort(cand.begin(), cand.end(), [&](int a, int b) { return H0[a] > H0[b]; });
		std::vector<int> src;
		for (int i : cand) {
			if (H0[i] < SEA + 6 && src.size() >= 3) break;
			bool far = true;
			for (int j : src) {
				int dx = i % SX - j % SX, dz = i / SX - j / SX;
				if (dx * dx + dz * dz < 26 * 26) far = false;
			}
			if (far) src.push_back(i);
			if (src.size() >= 6) break;
		}

		static const int DX8[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
		static const int DZ8[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
		int rid = 0;
		for (int s : src) {
			std::vector<char> vis(N, 0);
			int x = s % SX, z = s / SX;
			int L = std::max(SEA, H0[s] - 1);
			int lakes = 0;
			for (int step = 0; step < 900; step++) {
				int i = z * SX + x;
				vis[i] = 1;
				if (rk[i] != W_NONE && owner[i] != rid) break; // joined another river or a pond
				if (val0[i] < thr0 - 0.06f) break; // reached the sea
				L = std::max(SEA, std::min(L, H0[i] - 1)); // water never climbs back up
				carve_disc(x, z, 1.5f, L, W_RIVER, rid);
				int best = -1, bx = 0, bz = 0;
				float bv = 1e9f;
				for (int d = 0; d < 8; d++) {
					int nx = x + DX8[d], nz = z + DZ8[d];
					if (nx < 3 || nz < 3 || nx >= SX - 3 || nz >= SZ - 3) continue;
					int ni = nz * SX + nx;
					if (vis[ni]) continue;
					float v = val0[ni] + 0.012f * hval(nx, rid, nz, S + 910u); // small meander
					if (v < bv) {
						bv = v;
						best = ni;
						bx = nx;
						bz = nz;
					}
				}
				if (best < 0) break;
				if (bv > val0[i] + 0.0005f && lakes < 3 && step > 3 && L > SEA) {
					carve_disc(x, z, 3.2f, L, W_LAKE, rid); // stuck in a dip: still water collects here
					lakes++;
				}
				x = bx;
				z = bz;
			}
			rid++;
		}
	}

	// ---- 5. Final sea level: rivers and ponds count as water, so land is still exactly 1/4 ----
	for (int i = 0; i < N; i++) {
		if (rl[i] > 0) val[i] = -10.0f;
	}
	const float thr1 = quant(val);

	std::vector<int> H(N), WL(N, 0);
	std::vector<char> is_land(N, 0);
	for (int i = 0; i < N; i++) {
		float diff = val[i] - thr1;
		if (rl[i] > 0) {
			H[i] = std::max(2, rl[i] - 2);
			WL[i] = rl[i];
		} else if (diff >= 0) {
			int h = height_of(i, diff);
			if (lev[i] > h) h = lev[i];
			H[i] = std::min(h, SY - 5);
			is_land[i] = 1;
		} else {
			H[i] = height_of(i, diff);
			WL[i] = SEA;
		}
	}

	// ---- 6. Fill the columns: top layers by biome, rock with ores, limestone and caves ----
	out.blocks.assign((size_t)SX * SY * SZ, AIR);
	const int SNOWLINE = SEA + 16;

	auto rock = [&](int x, int y, int z, int h) -> uint8_t {
		if (y > h - 4 || y < 2) return STONE;
		uint32_t a = hash3((x >> 1) + (y >> 1) * 7919, z >> 1, seed + 11);
		if (a % 38 == 0) return COAL_ORE;
		uint32_t c = hash3((x >> 1) + (y >> 1) * 104729, z >> 1, seed + 23);
		if (y <= h - 8 && c % 55 == 0) return IRON_ORE;
		return STONE;
	};

	// Caves: limestone caverns in limestone, lava tubes and deep chambers in other rock. Lava fills what is low.
	constexpr float LIME_T = 0.02f, CAVERN_T = 0.24f, TUBE_EPS = 0.040f, TUBE_EPS_DEEP = 0.060f, DEEP_T = 0.26f;
	auto is_lime = [&](int x, int y, int z) { return fbm(x * 0.030f, y * 0.050f, z * 0.030f, S + 401u, 2) > LIME_T; };
	auto cave_at = [&](int x, int y, int z, bool lime) -> bool {
		if (lime) return fbm(x * 0.050f, y * 0.075f, z * 0.050f, S + 402u, 2) > CAVERN_T;
		float eps = (y <= 14) ? TUBE_EPS_DEEP : TUBE_EPS;
		float a = fbm(x * 0.035f, y * 0.050f, z * 0.035f, S + 403u, 2);
		if (std::fabs(a) < eps) {
			float b = fbm(x * 0.035f, y * 0.050f, z * 0.035f, S + 404u, 2);
			if (std::fabs(b) < eps) return true;
		}
		if (y <= 11 && fbm(x * 0.045f, y * 0.070f, z * 0.045f, S + 405u, 2) > DEEP_T) return true;
		return false;
	};

	for (int z = 0; z < SZ; z++) {
		for (int x = 0; x < SX; x++) {
			int i = z * SX + x;
			int h = H[i];
			bool land = is_land[i] != 0;
			uint8_t topb, subb;
			int subdepth;
			if (rl[i] > 0) {
				topb = rk[i] == W_RIVER ? GRAVEL : (rk[i] == W_LAKE ? SAND : MUD);
				subb = rk[i] == W_RIVER ? GRAVEL : DIRT;
				subdepth = 2;
			} else if (land) {
				int jit = (int)(3.0f * hval(x, 0, z, S + 950u));
				int sl = SNOWLINE + jit;
				if (h >= sl) {
					topb = SNOW; subb = STONE; subdepth = 0;
				} else if (h >= sl - 5) {
					topb = STONE; subb = STONE; subdepth = 0; // bare rock below the snow
				} else if (bio[i] == B_DESERT) {
					topb = SAND; subb = SANDSTONE; subdepth = 4;
				} else if (bio[i] == B_WETLAND) {
					topb = MUD; subb = DIRT; subdepth = 3;
				} else if (h <= SEA + 2) {
					topb = SAND; subb = SAND; subdepth = 3; // beach
				} else {
					topb = GRASS; subb = DIRT; subdepth = 3;
				}
			} else {
				topb = (h >= SEA - 6) ? SAND : DIRT;
				subb = DIRT;
				subdepth = 2;
			}
			bool caves_here = land && rl[i] == 0;
			for (int y = 0; y <= h; y++) {
				uint8_t b;
				if (y == h) b = topb;
				else if (y >= h - subdepth) b = subb;
				else {
					b = rock(x, y, z, h);
					if (caves_here && y >= 3 && y <= h - 4) {
						bool lime = is_lime(x, y, z);
						if (cave_at(x, y, z, lime)) {
							b = (y <= LAVA_Y) ? LAVA : AIR;
						} else if (lime && b == STONE) {
							b = LIMESTONE;
						}
					} else if (b == STONE && y > 2 && y <= h - 4) {
						// limestone also lies under rivers and the sea floor
						if (is_lime(x, y, z)) b = LIMESTONE;
					}
				}
				out.blocks[idx3(x, y, z)] = b;
			}
			for (int y = h + 1; y <= WL[i]; y++) out.blocks[idx3(x, y, z)] = WATER;
		}
	}

	// ---- 7. Cave mouths: a few ramps from the surface down into a cave ----
	out.entrances = 0;
	{
		const int CELL = 22;
		for (int cz = 0; cz < SZ / CELL; cz++) {
			for (int cx = 0; cx < SX / CELL; cx++) {
				uint32_t hh = ihash(cx, cz, 0, S + 960u);
				if (hh % 2u != 0u) continue;
				bool done = false;
				for (int attempt = 0; attempt < 4 && !done; attempt++) {
					uint32_t a = ihash(cx, cz, attempt + 1, S + 961u);
					int x0 = cx * CELL + 3 + (int)(a % (uint32_t)(CELL - 6));
					int z0 = cz * CELL + 3 + (int)((a >> 12) % (uint32_t)(CELL - 6));
					int i0 = z0 * SX + x0;
					if (!is_land[i0] || rl[i0] > 0 || H[i0] < SEA + 3) continue;
					uint8_t top = out.blocks[idx3(x0, H[i0], z0)];
					if (top != GRASS && top != SAND && top != STONE) continue;
					int dir = (int)((a >> 24) & 3u);
					int dx = dir == 0 ? 1 : dir == 1 ? -1 : 0;
					int dz = dir == 2 ? 1 : dir == 3 ? -1 : 0;
					int px_ = -dz, pz_ = dx; // sideways
					int h0 = H[i0];

					// Walk the ramp first without cutting. It must reach a cave that is not at lava height.
					bool ok = false;
					int len = 0;
					for (int s = 0; s < 100; s++) {
						int px = x0 + dx * s, pz = z0 + dz * s, py = h0 - s / 2;
						if (px < 3 || pz < 3 || px >= SX - 3 || pz >= SZ - 3 || py < LAVA_Y + 4) break;
						bool bad = false;
						for (int w = -1; w <= 1 && !bad; w++) {
							for (int oy = 0; oy <= 2; oy++) {
								uint8_t b = out.blocks[idx3(px + px_ * w, py + oy, pz + pz_ * w)];
								if (b == WATER || b == LAVA) { bad = true; break; }
							}
						}
						if (bad) break;
						if (s > 6 && out.blocks[idx3(px, py + 1, pz)] == AIR && out.blocks[idx3(px, py, pz)] == AIR) {
							ok = true;
							len = s;
							break;
						}
					}
					if (!ok) continue;

					for (int s = 0; s <= len; s++) {
						int px = x0 + dx * s, pz = z0 + dz * s, py = h0 - s / 2;
						for (int w = -1; w <= 1; w++) {
							int cxp = px + px_ * w, czp = pz + pz_ * w;
							int top_y = (s <= 5) ? H[czp * SX + cxp] : py + 2; // the first blocks are open to the sky
							for (int y = py; y <= std::max(py + 2, top_y); y++) {
								uint8_t &b = out.blocks[idx3(cxp, y, czp)];
								if (b != WATER && b != LAVA) b = AIR;
							}
						}
					}
					out.entrances++;
					done = true;
				}
			}
		}
	}

	// ---- 8. Trees by biome: dense forest, few on hills and plains, some in wetland ----
	out.trees.clear();
	auto place_tree = [&](int x, int h, uint32_t hash, int z) {
		int th = 4 + (int)((hash >> 8) % 2);
		auto put = [&](int px, int py, int pz, uint8_t b) {
			if (px < 0 || py < 0 || pz < 0 || px >= SX || py >= SY || pz >= SZ) return;
			if (out.blocks[idx3(px, py, pz)] == AIR) out.blocks[idx3(px, py, pz)] = b;
		};
		for (int i = 1; i <= th; i++) put(x, h + i, z, TRUNK);
		for (int dy = th - 1; dy <= th + 1; dy++) {
			int r = (dy <= th) ? 2 : 1;
			for (int dx = -r; dx <= r; dx++) {
				for (int dz = -r; dz <= r; dz++) {
					if (r == 2 && std::abs(dx) == 2 && std::abs(dz) == 2) continue;
					put(x + dx, h + dy, z + dz, LEAVES);
				}
			}
		}
		out.trees.push_back({ x, h, z });
	};
	for (int z = 3; z < SZ - 3; z++) {
		for (int x = 3; x < SX - 3; x++) {
			int i = z * SX + x;
			if (!is_land[i] || rl[i] > 0) continue;
			int h = H[i];
			uint8_t top = out.blocks[idx3(x, h, z)];
			uint32_t denom = 0;
			if (top == GRASS && h >= SEA + 3) {
				denom = bio[i] == B_FOREST ? 16u : bio[i] == B_HILLS ? 45u : 420u;
			} else if (top == MUD && h >= SEA + 1) {
				denom = 40u;
			}
			if (denom == 0) continue;
			uint32_t hv = hash3(x, z, seed);
			if (hv % denom != 0) continue;
			bool crowded = false;
			for (int dz = -1; dz <= 1 && !crowded; dz++) {
				for (int dx = -1; dx <= 1; dx++) {
					if (out.blocks[idx3(x + dx, h + 1, z + dz)] == TRUNK) { crowded = true; break; }
				}
			}
			if (!crowded) place_tree(x, h, hv, z);
		}
	}

	out.ground = H;
	out.biome = bio;
	out.water.assign(N, W_NONE);
	for (int i = 0; i < N; i++) out.water[i] = rk[i];
}

} // namespace wg
