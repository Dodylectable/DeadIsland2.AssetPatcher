cmake_minimum_required(VERSION 3.25)
project(DeadIsland2.AssetPatcher CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static MSVC runtime (/MT, /MTd in Debug) so the shipped exe runs without the VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Warnings and Windows defines shared by every target.
function(patcher_settings Target)
    if(MSVC)
        target_compile_options(${Target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${Target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    target_compile_definitions(${Target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
endfunction()

# Everything but main(). COM (folder and file dialogs) needs ole32/shell32/uuid, SHA-1 needs bcrypt.
add_library(PatcherCore STATIC
        source/ClassPolicy.cpp
        source/Config.cpp
        source/Edits.cpp
        source/IO.cpp
        source/Packaging.cpp
        source/Dambuster/Collision.cpp
        source/Dambuster/MaterialInstance.cpp
        source/Dambuster/SkeletalMesh.cpp
        source/Dambuster/StaticMesh.cpp
        source/Unreal/CityHash.cpp
        source/Unreal/Collision.cpp
        source/Unreal/IoStore.cpp
        source/Unreal/NativeWalker.cpp
        source/Unreal/PakFile.cpp
        source/Unreal/PropertyTags.cpp
        source/Unreal/SkeletalMeshRenderData.cpp
        source/Unreal/StaticMeshRenderData.cpp
        source/Unreal/ZenPackage.cpp)
target_include_directories(PatcherCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/source")
target_link_libraries(PatcherCore PUBLIC ole32 shell32 uuid bcrypt)
patcher_settings(PatcherCore)

# The exe: main, the manifest (long paths, UTF-8 code page) and the version info.
add_executable(Patcher source/Patcher.cpp Patcher.manifest source/Version.rc)
target_link_libraries(Patcher PRIVATE PatcherCore)
patcher_settings(Patcher)
set_target_properties(Patcher PROPERTIES OUTPUT_NAME "DeadIsland2.AssetPatcher")

# The "release" preset sets PATCHER_DIST_DIR to dist/, so the finished exe lands there without the build files.
set(PATCHER_DIST_DIR "" CACHE PATH "If set, the built exe is copied here")
if(PATCHER_DIST_DIR)
    add_custom_command(TARGET Patcher POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${PATCHER_DIST_DIR}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Patcher>" "${PATCHER_DIST_DIR}"
            COMMENT "Copying DeadIsland2.AssetPatcher.exe to ${PATCHER_DIST_DIR}"
            VERBATIM)
endif()
