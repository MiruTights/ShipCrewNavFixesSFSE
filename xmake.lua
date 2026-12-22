includes(os.getenv("COMMONLIBSF_ROOT") or "lib/commonlibsf")
set_project("Mosher_ShipCrewNavFixes")
local patch = 0
set_version("0.6." .. patch)
set_languages("c++23")
set_warnings("allextra")
add_rules("mode.release", "mode.releasedbg")

option("crew_probe")
    set_default(false)
    set_showmenu(true)
option_end()

-- Build only the x86 decoder. The same static library is used by the offline audit.
local decoder = "build/deps/capstone-5.0.9/src"
target("crew-decoder")
    set_kind("static")
    set_warnings("none")
    add_includedirs(decoder .. "/include", {public = true})
    add_defines("CAPSTONE_HAS_X86", "CAPSTONE_USE_SYS_DYN_MEM", "CAPSTONE_X86_ATT_DISABLE")
    add_files(decoder .. "/*.c", decoder .. "/arch/X86/*.c")
    remove_files(decoder .. "/arch/X86/X86ATTInstPrinter.c")
target_end()

target("Mosher_ShipCrewNavFixes")
    -- Own the SFSE version export so a dependency update cannot silently change compatibility.
    add_deps("commonlibsf", "crew-decoder")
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

target_end()

-- This target cannot install the mod. Deliberately exclude plugin.cpp, gameplay and startup patching.
target("Mosher_ShipCrewNavFixes_CompatibilityProbe")
    set_default(false)
    set_kind("shared")
    add_deps("commonlibsf", "crew-decoder")
    add_defines("NOMINMAX", "WIN32_LEAN_AND_MEAN", "CREW_COMPAT", "CREW_DEV", "CREW_TRACE", "CREW_PROBE",
                "CREW_BUILD_PATCH=" .. patch)
    add_includedirs("src")
    add_files("diagnostics/compatibility-probe.cpp", "src/runtime/library.cpp", "src/runtime/resolver.cpp",
              "src/runtime/address-validator.cpp")
    add_shflags("/PDBALTPATH:%_PDB%", {force = true})
target_end()

-- Prepare the real release patch batch in a separate process without publishing it.
target("crew-dry-run")
    set_default(false)
    add_defines("CREW_OFFLINE_TEST")
    set_kind("binary")
    add_deps("commonlibsf", "crew-decoder")
    add_defines("NOMINMAX", "WIN32_LEAN_AND_MEAN")
    add_includedirs("src")
    add_files("tests/runtime/dry-run.cpp", "src/ship-mesh.cpp", "src/mesh/seam-weld.cpp",
              "src/runtime/addresses.cpp", "src/runtime/library.cpp", "src/runtime/resolver.cpp",
              "src/runtime/providers/provider-factory.cpp", "src/runtime/address-validator.cpp")
target_end()
