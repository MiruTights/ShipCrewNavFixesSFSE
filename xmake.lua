includes(os.getenv("COMMONLIBSF_ROOT") or "lib/commonlibsf")
set_project("Mosher_ShipCrewNavFixes")
local patch = is_mode("releasedbg") and 79 or 3
set_version("0.5." .. patch)
set_languages("c++23")
set_warnings("allextra")
add_rules("mode.release", "mode.releasedbg")

option("crew_probe")
    set_default(false)
    set_showmenu(true)
option_end()

target("Mosher_ShipCrewNavFixes")
    -- Own the SFSE version export so a dependency update cannot silently change compatibility.
    add_deps("commonlibsf")
    add_rules("commonlib.plugin")
    add_defines("CREW_BUILD_PATCH=" .. patch)
    on_load(function(target)
        target:data_set("commonlib.plugin.config", {
            name = "Mosher_ShipCrewNavFixes",
            author = "Mosher",
            description = "Ship interior navigation and crew route fixes"
        })
    end)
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
