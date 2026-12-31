# Installed copies only take an update with a higher version number, so a release
# that reuses the published number would never reach them.
if(NOT DEFINED SOURCE_ROOT OR NOT DEFINED PUBLISHED_MANIFEST)
    message(FATAL_ERROR "CheckReleaseVersion.cmake requires SOURCE_ROOT and PUBLISHED_MANIFEST")
endif()

file(READ "${SOURCE_ROOT}/CMakeLists.txt" project_file)
if(NOT project_file MATCHES "project\\(DewralMapEditor VERSION ([0-9]+\\.[0-9]+\\.[0-9]+)")
    message(FATAL_ERROR "CMakeLists.txt does not declare a stable project version")
endif()
set(new_version "${CMAKE_MATCH_1}")

file(READ "${PUBLISHED_MANIFEST}" manifest)
string(JSON published_version GET "${manifest}" version)
if(NOT new_version VERSION_GREATER published_version)
    message(FATAL_ERROR "Version ${new_version} is not higher than the published ${published_version}. "
        "Raise project(DewralMapEditor VERSION ...) in CMakeLists.txt.")
endif()

message(STATUS "Release ${new_version} follows the published ${published_version}")
