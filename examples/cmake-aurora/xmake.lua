set_project("aurora")
set_version("1.2.0")
set_languages("cxx23")
add_rules("mode.debug", "mode.release")

option("BUILD_TESTING", {default = true})

target("aurora_image")
    set_kind("static")
    add_files("src/image.cpp")
    add_includedirs("include", {public = true})
    add_cxxflags("-Wall")
    if is_mode("debug") then
        add_defines("AURORA_CHECKS=1")
    end

target("thumb")
    set_kind("binary")
    add_files("src/cli.cpp")
    add_deps("aurora_image")

if has_config("BUILD_TESTING") then
    target("image_test")
        set_kind("binary")
        add_files("tests/edge.cpp")
        add_deps("aurora_image")
        add_tests("edge.alpha", {run_timeout = 10000})
end
