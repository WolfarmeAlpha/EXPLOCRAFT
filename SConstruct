#!/usr/bin/env python
env = SConscript("godot-cpp/SConstruct")
env.Append(CPPPATH=["."])
sources = [f for f in Glob("*.cpp") if str(f) != "worldgen_test.cpp"]
library = env.SharedLibrary(
    "bin/libexplocraft{}{}".format(env["suffix"], env["SHLIBSUFFIX"]),
    source=sources,
)
Default(library)
