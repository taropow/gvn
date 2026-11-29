# Build from the same pinned upstream source snapshots used by Aigle's Cargo.lock.
include(ExternalProject)
set(avif_prefix "${CMAKE_CURRENT_BINARY_DIR}/avif-static")
set(avif_install "${avif_prefix}/install")
file(MAKE_DIRECTORY "${avif_install}/include")
set(avif_runtime -DCMAKE_POLICY_DEFAULT_CMP0091=NEW
  -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded$<$<CONFIG:Debug>:Debug>
  -DCMAKE_INSTALL_PREFIX=${avif_install} -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF)
ExternalProject_Add(gvn_aom_build
  PREFIX "${avif_prefix}/aom"
  URL "https://static.crates.io/crates/libaom-sys/libaom-sys-0.18.1+libaom.3.15.3.crate"
  URL_HASH SHA256=4fb571e6ba72de3f95bf11a86724aecb2e21a7aa396a205c84e65fb7ac1c842b
  SOURCE_SUBDIR vendor
  CMAKE_ARGS ${avif_runtime} -DENABLE_DOCS=OFF -DENABLE_EXAMPLES=OFF -DENABLE_TESTS=OFF
    -DENABLE_TESTDATA=OFF -DENABLE_TOOLS=OFF -DENABLE_APPS=OFF
  BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --config $<CONFIG> --parallel 4
  INSTALL_COMMAND "${CMAKE_COMMAND}" --install <BINARY_DIR> --config $<CONFIG>)
ExternalProject_Add(gvn_avif_build
  DEPENDS gvn_aom_build
  PREFIX "${avif_prefix}/libavif"
  URL "https://static.crates.io/crates/libavif-sys/libavif-sys-0.18.0+libavif.1.4.2.crate"
  URL_HASH SHA256=d3147ece4edd43fce03ab0b2f465a9c3f852c90adfa205aea4125315e8fb564f
  SOURCE_SUBDIR libavif
  CMAKE_ARGS ${avif_runtime} -DAVIF_CODEC_AOM=SYSTEM -DAOM_LIBRARY=${avif_install}/lib/aom.lib
    -DAOM_INCLUDE_DIR=${avif_install}/include -DAVIF_BUILD_TESTS=OFF -DAVIF_BUILD_APPS=OFF
    -DCMAKE_DISABLE_FIND_PACKAGE_libsharpyuv=ON -DAVIF_LIBYUV=OFF
  BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --config $<CONFIG> --parallel 4
  INSTALL_COMMAND "${CMAKE_COMMAND}" --install <BINARY_DIR> --config $<CONFIG>)
add_library(gvn_avif_codec INTERFACE)
add_dependencies(gvn_avif_codec gvn_avif_build)
target_include_directories(gvn_avif_codec INTERFACE "${avif_install}/include")
target_link_libraries(gvn_avif_codec INTERFACE "${avif_install}/lib/avif.lib" "${avif_install}/lib/aom.lib")
