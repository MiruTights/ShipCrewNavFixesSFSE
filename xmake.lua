includes(os.getenv("COMMONLIBSF_ROOT") or "lib/commonlibsf")
set_project("Mosher_ShipCrewNavFixes")
set_version(is_mode("releasedbg") and "0.5.79" or "0.5.1")
set_languages("c++23")
set_warnings("allextra")
add_rules("mode.release", "mode.releasedbg")

option("crew_probe")
    set_default(false)
    set_showmenu(true)
option_end()

target("Mosher_ShipCrewNavFixes")
    add_rules("commonlibsf.plugin", {
        name = "Mosher_ShipCrewNavFixes",
        author = "Mosher",
        description = "Ship interior navigation and crew route fixes"
    })
    add_defines("NOMINMAX", "WIN32_LEAN_AND_MEAN")
    if is_mode("release") and has_config("crew_probe") then
        add_defines("CREW_PROBE")
        add_includedirs(".")
        add_files("diagnostics/release-probe.cpp")
    elseif is_mode("releasedbg") then
        add_defines("CREW_DEV", "CREW_TRACE")
        add_includedirs(".")
    end
    add_includedirs("src")
    add_files("src/**.cpp")
    add_shflags("/PDBALTPATH:%_PDB%", {force = true})
