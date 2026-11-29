#!/usr/bin/env python
# Builds the EXPLOCRAFT C++ library (GDExtension) with godot-cpp.
env = SConscript("godot-cpp/SConstruct")
env.Append(CPPPATH=["src/"])
sources = Glob("src/*.cpp")
library = env.SharedLibrary(
    "bin/libexplocraft{}{}".format(env["suffix"], env["SHLIBSUFFIX"]),
    source=sources,
)
Default(library)
