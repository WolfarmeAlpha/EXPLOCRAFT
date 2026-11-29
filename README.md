# EXPLOCRAFT

Godot 4.3 + C++ (GDExtension). Step 1: blocky 1 m world, walk, jump, dig, place.
Step 2: Earth map (exactly 3/4 sea, one big landmass + islands), static water + swimming, trees, spawn on land near a tree.
Step 3: day/night cycle (20 min, sun + moon), health, hunger, thirst, fall damage, drinking (E or DRINK button).
Step 4: bag (27 slots) + hotbar (9 slots), digging collects blocks, placing uses the selected slot, stars at night.
Step 5: sticks (from leaves), stick bundles, stick tools, axe cuts trees (they fall into logs), logs to wood, crafting table, wood and stone tools, coal and iron ore, furnace, iron ingots. Crafting menu: C on PC, CRAFT button on Android.
Step 6: nicer look: soft procedural grain on blocks (from world position, no grid lines), baked corner shadows (ambient occlusion), haze and fog, bigger sun glow, film tone mapping, moving water with shine, better sun and moon shadows.
Step 7: automatic saving every 30 seconds and when the game closes or pauses (world changes, player position, health, hunger, thirst, bag and hotbar, time of day). The game continues the saved world by itself. NEW WORLD button in the bag screen (tap twice) makes a new random world.

Step 8: world generation v2 (generation version 2, so an old save is skipped and a new world is made). Six biomes: forest, plains, hills, desert, snow mountains, wetland. Rivers start in the hills and mountains and run to the sea, with still-water lakes in dips and ponds in wetland. Caves in two kinds: limestone caverns and lava tubes, with glowing lava deep down (lava burns: 8 health per second, you move slowly in it). A few cave mouths open to the surface as ramps. New blocks: snow, sandstone, mud, limestone, lava, gravel. The sea is still exactly 3/4 of the map. The terrain code is in src/worldgen.h and has no Godot code in it, so it can be tested alone: `cd tools && g++ -O2 -std=c++17 -I../src worldgen_test.cpp -o wgtest && ./wgtest 6 .` (writes top-down maps and cave slices as .ppm files).

## Controls
PC: WASD, Space, left click = dig, right click = place, Q / wheel = change block, C = crafting, Esc = free mouse.
Android: left side = move stick, right side = drag to look, buttons JUMP / DIG / PLACE / NEXT / DRINK / BAG / CRAFT.

## Get the APK (step by step)
1. Make a GitHub repository (or open your existing EXPLOCRAFT one).
2. Upload ALL files from this zip, keeping the folders (src, tools, .github/workflows). The hidden `.github` folder must be uploaded too, or GitHub will not build.
3. Open the Actions tab and run "Build Android APK" (it also runs on every push to main). It takes about 15 to 25 minutes.
4. When it turns green, open that run, scroll to Artifacts and download EXPLOCRAFT-apk. Unzip it and install EXPLOCRAFT-debug.apk on the phone.
The first step of the run tests the world generator. If that step is red, the terrain code is broken; if a later step is red, send the error text.

Short version: GitHub -> Actions -> "Build Android APK" -> latest run -> Artifacts -> EXPLOCRAFT-apk.
Runs on every push, or press "Run workflow".

## Build locally (optional)
git clone -b godot-4.3-stable https://github.com/godotengine/godot-cpp.git
scons platform=linux target=template_debug
Then open the folder in Godot 4.3.
