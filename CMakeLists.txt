cmake_minimum_required(VERSION 3.22)
# Check if building with MetaModule SDK
if(DEFINED METAMODULE_SDK_DIR)
    # Sets the ARM toolchain and declares the SDK targets. Must come before project().
    include(${METAMODULE_SDK_DIR}/plugin.cmake)

    project(Autinn VERSION 2.0 DESCRIPTION "Autinn VCV Plugin Modules" LANGUAGES C CXX ASM)

    add_library(Autinn STATIC)

    file(GLOB_RECURSE SOURCES "src/*.cpp" "src/*.hpp")
    target_sources(Autinn PRIVATE ${SOURCES})

    # The MetaModule rack-interface headers are C++20 (the SDK builds its own target with
    # CXX_STANDARD 20). Our sources include those headers, so they must be compiled as C++20 too.
    set_target_properties(Autinn PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

    # METAMODULE lets the sources leave out desktop-only features (clipboard etc.).
    target_compile_definitions(Autinn PRIVATE METAMODULE)
    target_compile_options(Autinn PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-include cstdint>)

    target_include_directories(Autinn PRIVATE
            "${METAMODULE_SDK_DIR}/rack-interface/include"
            "${METAMODULE_SDK_DIR}/rack-interface/dep/include"
    )

    # PNGs made from res/*.svg by the SDK's scripts/SvgToPng.py (see .github/workflows/metamodule.yml).
    # res/X.svg -> assets/X.png, res/ComponentLibrary/X.svg -> assets/ComponentLibrary/X.png
    if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/assets")
        message(WARNING "assets/ not found: the plugin will have no graphics. Run SvgToPng.py first.")
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/assets")
    endif()

    create_plugin(
            SOURCE_LIB      Autinn
            PLUGIN_NAME     Autinn
            SOURCE_ASSETS   "${CMAKE_CURRENT_LIST_DIR}/assets"
            PLUGIN_JSON     "${CMAKE_CURRENT_LIST_DIR}/plugin.json"
            DESTINATION     "${CMAKE_BINARY_DIR}"
    )
else()
    project(Autinn_IDE)
    set(CMAKE_CXX_STANDARD 11)

    # Allow overriding SDK path, but default to your local path if missing
    if(NOT DEFINED RACK_SDK_DIR)
        set(RACK_SDK_DIR "D:/Rack-SDK")
    endif()

    include_directories("${RACK_SDK_DIR}/include")
    include_directories("${RACK_SDK_DIR}/dep/include")
    include_directories("src")

    file(GLOB_RECURSE SOURCES "src/*.cpp")
    add_library(AutinnDummy SHARED ${SOURCES})
endif()