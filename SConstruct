env = SConscript("godot-cpp/SConstruct")
env.Append(CPPPATH=["."])
sources = Glob("*.cpp")
library = env.SharedLibrary(
    "bin/libexplocraft{}{}".format(env["suffix"], env["SHLIBSUFFIX"]),
    source=sources,
)
Default(library)
