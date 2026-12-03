# libusb for SDL's GameCube adapter driver on macOS (Nintendo's WUP-028 and adapters in its mode,
# 057e:0337). SDL reaches the adapter only through libusb; without it the adapter shows up as
# nothing at all. tools/build_macos.sh keeps Homebrew out of the build (the .app must run on
# another Mac) and turns off pkg-config, so SDL never found a libusb: the Mac builds had no
# adapter support. Here libusb is built from source (libusb-cmake, which carries libusb itself),
# static and for the build's architecture and deployment target, while CMake configures, since
# SDL's configure links a test program against it. SDL is then pointed at it through its own
# FindLibUSB's cache variables and links it in statically (the .app needs no dylib next to it).
# Windows needs none of this: Aurora's SDL3 package for Windows has libusb built in. Linux's
# SDL finds the system's libusb (libusb-1.0-0-dev) and loads libusb-1.0.so.0 at run time.
#
# libusb is LGPL-2.1; its license goes into THIRD_PARTY_NOTICES.txt with the rest of _deps.

include(FetchContent)
set(R2_LIBUSB_TAG "v1.0.30-0" CACHE STRING "libusb-cmake tag (https://github.com/libusb/libusb-cmake)")
FetchContent_Declare(libusb
    GIT_REPOSITORY https://github.com/libusb/libusb-cmake.git
    GIT_TAG ${R2_LIBUSB_TAG}
    GIT_SHALLOW TRUE
    GIT_SUBMODULES libusb
    SOURCE_SUBDIR do-not-add  # populated only: built below, outside this project
)
FetchContent_MakeAvailable(libusb)

set(_r2_libusb_build "${CMAKE_BINARY_DIR}/libusb-build")
set(_r2_libusb_prefix "${CMAKE_BINARY_DIR}/libusb-install")
set(_r2_libusb_lib "${_r2_libusb_prefix}/lib/libusb-1.0.a")
set(_r2_libusb_stamp "${_r2_libusb_prefix}/built-2-${R2_LIBUSB_TAG}-${CMAKE_OSX_ARCHITECTURES}-${CMAKE_OSX_DEPLOYMENT_TARGET}")
if(NOT EXISTS "${_r2_libusb_stamp}")
    message(STATUS "libusb: building ${R2_LIBUSB_TAG} (static) for SDL's GameCube adapter driver")
    file(REMOVE_RECURSE "${_r2_libusb_build}" "${_r2_libusb_prefix}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${libusb_SOURCE_DIR}" -B "${_r2_libusb_build}" -G "${CMAKE_GENERATOR}"
            -DCMAKE_BUILD_TYPE=Release
            "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
            "-DCMAKE_OSX_ARCHITECTURES=${CMAKE_OSX_ARCHITECTURES}"
            "-DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}"
            "-DCMAKE_INSTALL_PREFIX=${_r2_libusb_prefix}"
            -DCMAKE_INSTALL_LIBDIR=lib
            -DCMAKE_POSITION_INDEPENDENT_CODE=ON
            -DLIBUSB_BUILD_SHARED_LIBS=OFF
            -DLIBUSB_BUILD_EXAMPLES=OFF
            -DLIBUSB_BUILD_TESTING=OFF
            -DLIBUSB_EXPORT_INSTALL_TARGETS=OFF
            # newer SDKs have pipe2 (macOS 27+), which the deployment target (13) lacks: the
            # check would find it and libusb call it on older Macs. libusb falls back to pipe.
            -DHAVE_PIPE2=OFF
        RESULT_VARIABLE _r2_rc)
    if(_r2_rc EQUAL 0)
        execute_process(COMMAND "${CMAKE_COMMAND}" --build "${_r2_libusb_build}" --target install RESULT_VARIABLE _r2_rc)
    endif()
    if(NOT _r2_rc EQUAL 0 OR NOT EXISTS "${_r2_libusb_lib}")
        message(FATAL_ERROR "libusb: the build failed (see above)")
    endif()
    file(TOUCH "${_r2_libusb_stamp}")
endif()

# SDL's cmake/FindLibUSB.cmake keeps these as they are; LibUSB::LibUSB carries the frameworks
# libusb's Darwin backend calls
set(LibUSB_INCLUDE_PATH "${_r2_libusb_prefix}/include/libusb-1.0" CACHE PATH "" FORCE)
set(LibUSB_LIBRARY "${_r2_libusb_lib}" CACHE FILEPATH "" FORCE)
set(LibUSB_LINK_LIBRARIES "-framework CoreFoundation;-framework IOKit;-framework Security" CACHE STRING "" FORCE)
set(SDL_HIDAPI_LIBUSB ON CACHE BOOL "" FORCE)
set(SDL_HIDAPI_LIBUSB_SHARED OFF CACHE BOOL "" FORCE)  # linked in, not loaded from a dylib
