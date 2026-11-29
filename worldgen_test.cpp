// Standalone test of src/worldgen.h (no Godot needed): g++ -O2 -std=c++17 -I../src worldgen_test.cpp -o wgtest
#include "worldgen.h"
#include <cstdio>
#include <cstdlib>
#include <string>
using namespace wg;

static const int SX = 192, SY = 64, SZ = 192, SEA = 26;

static void colors(uint8_t b, int &r, int &g, int &bl) {
	switch (b) {
		case GRASS: r=90; g=158; bl=64; break;
		case DIRT: r=122; g=87; bl=56; break;
		case STONE: r=128; g=128; bl=135; break;
		case SAND: r=217; g=201; bl=135; break;
		case LEAVES: r=40; g=110; bl=40; break;
		case WATER: r=30; g=90; bl=170; break;
		case SNOW: r=245; g=248; bl=255; break;
		case SANDSTONE: r=200; g=170; bl=110; break;
		case MUD: r=90; g=70; bl=45; break;
		case LIMESTONE: r=200; g=195; bl=175; break;
		case LAVA: r=255; g=120; bl=20; break;
		case GRAVEL: r=150; g=150; bl=150; break;
		case AIR: r=0; g=0; bl=0; break;
		default: r=255; g=0; bl=255;
	}
}

int main(int argc, char **argv) {
	int nseeds = argc > 1 ? atoi(argv[1]) : 6;
	int failures = 0;
	std::string outdir = argc > 2 ? argv[2] : ".";
	for (int seed = 1; seed <= nseeds; seed++) {
		int p_seed = seed * 7919;
		const int N = SX * SZ;
		std::vector<float> val(N), hill(N);
		uint32_t hs = (uint32_t)p_seed * 2654435761u;
		float ccx = SX * (0.40f + 0.20f * (float)((hs >> 8) & 255) / 255.0f);
		float ccz = SZ * (0.40f + 0.20f * (float)((hs >> 16) & 255) / 255.0f);
		float radius = SX * 0.45f;
		for (int z = 0; z < SZ; z++) for (int x = 0; x < SX; x++) {
			float d = std::sqrt((x-ccx)*(x-ccx)+(z-ccz)*(z-ccz)) / radius;
			float c = 1.0f - d; if (c < 0) c = 0; c = c*c*(3-2*c);
			// stand-in for FastNoiseLite: fbm value noise scaled to look similar
			float nl = fbm(x*0.012f*2.0f,0,z*0.012f*2.0f,p_seed,4) * 0.9f;
			float ni = fbm(x*0.035f*2.0f,0,z*0.035f*2.0f,p_seed+101,3) * 0.9f;
			val[z*SX+x] = 1.1f*c + 0.5f*nl + 0.3f*ni;
			hill[z*SX+x] = fbm(x*0.05f*2.0f,0,z*0.05f*2.0f,p_seed+202,3) * 1.2f;
		}
		Out o;
		generate(p_seed, SX, SY, SZ, SEA, val, hill, o);

		// stats
		long water_cols = 0, cave_air = 0, lava = 0, lime = 0, under = 0; long bcount[5] = {0};
		long land_cols = 0; long river_cols[4] = {0}; int maxh = 0, minland = 99;
		for (int z = 0; z < SZ; z++) for (int x = 0; x < SX; x++) {
			int top = -1;
			for (int y = SY-1; y >= 0; y--) if (o.blocks[(y*SZ+z)*SX+x] != AIR) { top = y; break; }
			uint8_t tb = o.blocks[(top*SZ+z)*SX+x];
			bool w = (tb == WATER) || top <= SEA;
			// leaves/trunk sit on land, so check ground instead for trees
			int g = o.ground[z*SX+x];
			bool isw = (o.water[z*SX+x] != W_NONE) || g < SEA;
			(void)w;
			if (isw) water_cols++; else { land_cols++; bcount[o.biome[z*SX+x]]++; maxh = std::max(maxh, g); minland = std::min(minland, g); }
			river_cols[o.water[z*SX+x]]++;
			if (!isw) for (int y = 3; y <= g-4; y++) {
				uint8_t b = o.blocks[(y*SZ+z)*SX+x]; under++;
				if (b == AIR) cave_air++; else if (b == LAVA) lava++; else if (b == LIMESTONE) lime++;
			}
		}
		// Checks: exactly 3/4 water, all six biome kinds are present, there are rivers and trees.
		bool snow = false;
		for (size_t k = 0; k < o.blocks.size(); k++) if (o.blocks[k] == SNOW) { snow = true; break; }
		bool ok = water_cols * 4 == (long)N * 3 && bcount[0] > 0 && bcount[1] > 0 && bcount[2] > 0 && bcount[3] > 0 && bcount[4] > 0 && snow && river_cols[1] > 0 && !o.trees.empty();
		if (!ok) { failures++; printf("FAILED CHECKS for seed %d\n", seed); }
		printf("seed %d: water %.4f land %ld | biomes plains %ld forest %ld hills %ld desert %ld wetland %ld | river %ld lake %ld pond %ld | maxh %d | trees %zu | entrances %d | under-land voxels %ld: cave %.1f%% lava %.2f%% limestone %.1f%%\n",
			seed, (double)water_cols/N, land_cols, bcount[0], bcount[1], bcount[2], bcount[3], bcount[4], river_cols[1], river_cols[2], river_cols[3], maxh, o.trees.size(), o.entrances, under,
			100.0*cave_air/under, 100.0*lava/under, 100.0*lime/under);

		// top-down map
		FILE *f = fopen((outdir + "/map" + std::to_string(seed) + ".ppm").c_str(), "wb");
		int sc = 4;
		fprintf(f, "P6\n%d %d\n255\n", SX*sc, SZ*sc);
		for (int z = 0; z < SZ*sc; z++) for (int x = 0; x < SX*sc; x++) {
			int bx = x/sc, bz = z/sc; int top = -1;
			for (int y = SY-1; y >= 0; y--) if (o.blocks[(y*SZ+bz)*SX+bx] != AIR) { top = y; break; }
			uint8_t b = o.blocks[(top*SZ+bz)*SX+bx];
			int r,g,bl; colors(b,r,g,bl);
			float shade = 0.75f + 0.5f * std::min(1.0f, std::max(0.0f, (top - 10) / 50.0f));
			if (b == WATER) shade = 1.0f;
			unsigned char px[3] = { (unsigned char)std::min(255.0f, r*shade), (unsigned char)std::min(255.0f, g*shade), (unsigned char)std::min(255.0f, bl*shade) };
			fwrite(px, 1, 3, f);
		}
		fclose(f);
		// cave slice at y = 20 and y = 5 (air = black, lava orange, rock grey)
		for (int lv = 0; lv < 2; lv++) {
			int yy = lv == 0 ? 20 : 5;
			FILE *g2 = fopen((outdir + "/cave" + std::to_string(seed) + "_" + std::to_string(yy) + ".ppm").c_str(), "wb");
			fprintf(g2, "P6\n%d %d\n255\n", SX*sc, SZ*sc);
			for (int z = 0; z < SZ*sc; z++) for (int x = 0; x < SX*sc; x++) {
				uint8_t b = o.blocks[(yy*SZ+z/sc)*SX+x/sc];
				unsigned char px[3];
				if (b == AIR) { px[0]=px[1]=px[2]=0; }
				else if (b == LAVA) { px[0]=255; px[1]=120; px[2]=20; }
				else if (b == LIMESTONE) { px[0]=200; px[1]=195; px[2]=175; }
				else if (b == WATER) { px[0]=30; px[1]=90; px[2]=170; }
				else { px[0]=90; px[1]=90; px[2]=95; }
				fwrite(px, 1, 3, g2);
			}
			fclose(g2);
		}
	}
	printf(failures ? "%d seed(s) FAILED\n" : "all seeds passed\n", failures);
	return failures ? 1 : 0;
}
