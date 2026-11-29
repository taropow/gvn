find_program(GVN_CARGO cargo REQUIRED)
set(svg_manifest "${CMAKE_CURRENT_SOURCE_DIR}/src/svg_renderer/Cargo.toml")
set(svg_target "${CMAKE_CURRENT_BINARY_DIR}/svg-rust")
set(svg_library "${svg_target}/x86_64-pc-windows-msvc/release/gvn_svg.lib")
add_custom_command(OUTPUT "${svg_library}"
    COMMAND "${CMAKE_COMMAND}" -E env "CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS=-Ctarget-feature=+crt-static"
        "${GVN_CARGO}" build --locked --release --target x86_64-pc-windows-msvc
        --manifest-path "${svg_manifest}" --target-dir "${svg_target}"
    DEPENDS "${svg_manifest}" src/svg_renderer/Cargo.lock src/svg_renderer/src/lib.rs src/svg_renderer/src/generation.rs src/svg_renderer/src/avif_metadata.rs
    VERBATIM)
add_custom_target(gvn_svg_rust_build DEPENDS "${svg_library}")
add_library(gvn_svg_rust STATIC IMPORTED)
set_target_properties(gvn_svg_rust PROPERTIES IMPORTED_LOCATION "${svg_library}")
add_dependencies(gvn_svg_rust gvn_svg_rust_build)

add_library(gvn_svg STATIC src/svg.cpp src/imagegen_metadata.cpp)
target_link_libraries(gvn_svg PUBLIC gvn_core PRIVATE gvn_svg_rust advapi32 bcrypt ntdll synchronization userenv ws2_32)
target_link_options(gvn_svg INTERFACE "$<$<CONFIG:Debug>:/NODEFAULTLIB:libcmt>")
