cmake_minimum_required(VERSION 3.24)
project(ChupathingyCE_XB1_UWP LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")

option(HALO_UWP_XB1 "Enable Xbox One (2013 Jaguar APU) UWP target defines" ON)
option(HALO_D3D11_FL10_1 "Cap Direct3D 11 device creation to Feature Level 10_1" ON)
option(UWP_XB1_STANDALONE_SMOKE "Build Stage-1 Xbox One UWP Game Mode + D3D11 FL 10_1 hardware bring-up app" ON)
set(UWP_XB1_SDL3_ROOT "" CACHE PATH "Optional path to prebuilt XboxEmulationHub/SDL3-uwp (include + lib/x64/store)")

set(UWP_XB1_COMMON_DEFS
    WINAPI_FAMILY=WINAPI_FAMILY_APP
    _WIN32_WINNT=0x0A00
    NTDDI_VERSION=0x0A00000C
    _CRT_SECURE_NO_WARNINGS
    NOMINMAX
    $<$<BOOL:${HALO_UWP_XB1}>:HALO_XBOX_UWP=1>
    $<$<BOOL:${HALO_D3D11_FL10_1}>:HALO_D3D11_FL10_1=1>
)

add_library(uwp_xb1_platform STATIC
    uwp_xb1_compat.c
    uwp_xb1_host.cpp
)

target_include_directories(uwp_xb1_platform PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_compile_definitions(uwp_xb1_platform PUBLIC ${UWP_XB1_COMMON_DEFS})

target_compile_options(uwp_xb1_platform PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:/EHsc /permissive->
)

target_link_libraries(uwp_xb1_platform PUBLIC
    WindowsApp.lib
    d3d11.lib
    dxgi.lib
)

if(UWP_XB1_SDL3_ROOT AND EXISTS "${UWP_XB1_SDL3_ROOT}/include/SDL3/SDL.h")
    message(STATUS "uwp-xb1: linking SDL3-uwp from ${UWP_XB1_SDL3_ROOT}")
    target_compile_definitions(uwp_xb1_platform PUBLIC UWP_XB1_USE_SDL3=1)
    target_include_directories(uwp_xb1_platform PUBLIC "${UWP_XB1_SDL3_ROOT}/include")
    if(EXISTS "${UWP_XB1_SDL3_ROOT}/lib/x64/store/SDL3.lib")
        target_link_libraries(uwp_xb1_platform PUBLIC "${UWP_XB1_SDL3_ROOT}/lib/x64/store/SDL3.lib")
    elseif(EXISTS "${UWP_XB1_SDL3_ROOT}/lib/SDL3.lib")
        target_link_libraries(uwp_xb1_platform PUBLIC "${UWP_XB1_SDL3_ROOT}/lib/SDL3.lib")
    endif()
endif()

if(UWP_XB1_STANDALONE_SMOKE)
    add_executable(chupathingyce_xb1 WIN32
        uwp_xb1_host.cpp
        uwp_xb1_compat.c
    )
    target_compile_definitions(chupathingyce_xb1 PRIVATE
        ${UWP_XB1_COMMON_DEFS}
        UWP_XB1_STANDALONE_SMOKE=1
    )
    target_compile_options(chupathingyce_xb1 PRIVATE
        $<$<COMPILE_LANGUAGE:CXX>:/EHsc /permissive->
    )
    target_link_libraries(chupathingyce_xb1 PRIVATE
        WindowsApp.lib
        d3d11.lib
        dxgi.lib
    )
    if(UWP_XB1_SDL3_ROOT AND EXISTS "${UWP_XB1_SDL3_ROOT}/include/SDL3/SDL.h")
        target_compile_definitions(chupathingyce_xb1 PRIVATE UWP_XB1_USE_SDL3=1)
        target_include_directories(chupathingyce_xb1 PRIVATE "${UWP_XB1_SDL3_ROOT}/include")
        if(EXISTS "${UWP_XB1_SDL3_ROOT}/lib/x64/store/SDL3.lib")
            target_link_libraries(chupathingyce_xb1 PRIVATE "${UWP_XB1_SDL3_ROOT}/lib/x64/store/SDL3.lib")
        elseif(EXISTS "${UWP_XB1_SDL3_ROOT}/lib/SDL3.lib")
            target_link_libraries(chupathingyce_xb1 PRIVATE "${UWP_XB1_SDL3_ROOT}/lib/SDL3.lib")
        endif()
    endif()
    set_target_properties(chupathingyce_xb1 PROPERTIES
        VS_WINRT_COMPONENT OFF
    )
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "WindowsStore")
        set_target_properties(chupathingyce_xb1 PROPERTIES LINK_FLAGS "/APPCONTAINER")
    endif()
endif()
