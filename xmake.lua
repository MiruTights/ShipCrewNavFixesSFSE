includes(os.getenv("COMMONLIBSF_ROOT") or "lib/commonlibsf")
set_project("Mosher_ShipCrewNavFixes")
set_version("0.5.0")
set_languages("c++23")
set_warnings("allextra")
add_rules("mode.debug", "mode.releasedbg")

target("Mosher_ShipCrewNavFixes")
    add_rules("commonlibsf.plugin", {
        name = "Mosher_ShipCrewNavFixes",
        author = "Mosher",
        description = "Ship interior navigation and crew route fixes"
    })
    add_defines("NOMINMAX", "WIN32_LEAN_AND_MEAN")
    add_includedirs("src")
    add_files("src/**.cpp")
    add_shflags("/PDBALTPATH:%_PDB%", {force = true})
