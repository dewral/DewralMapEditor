if(NOT DEFINED SOURCE_ROOT OR NOT DEFINED TEST_ROOT)
    message(FATAL_ERROR "SOURCE_ROOT and TEST_ROOT are required")
endif()

file(MAKE_DIRECTORY "${TEST_ROOT}")
set(binary_archive "${TEST_ROOT}/DewralMapEditor-windows-x64.zip")
set(source_archive "${TEST_ROOT}/DewralMapEditor-source.zip")
file(WRITE "${source_archive}" "source package fixture")

# Rebuilding must replace both the version and the package identity, so local
# publications cannot accidentally reuse the previous release's metadata.
foreach(version IN ITEMS "1.2.3" "1.2.4")
    file(WRITE "${binary_archive}" "binary package fixture ${version}")
    execute_process(COMMAND "${CMAKE_COMMAND}"
        "-DRELEASE_ROOT=${TEST_ROOT}"
        "-DRELEASE_VERSION=${version}"
        "-DRELEASE_REPOSITORY=example/DME"
        -P "${SOURCE_ROOT}/cmake/CreateChecksums.cmake"
        RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Release metadata generation failed")
    endif()

    file(READ "${TEST_ROOT}/update-manifest.json" manifest)
    string(JSON schema GET "${manifest}" schemaVersion)
    string(JSON actual_version GET "${manifest}" version)
    string(JSON digest GET "${manifest}" sha256)
    string(JSON size GET "${manifest}" size)
    string(JSON download GET "${manifest}" downloadUrl)
    file(SHA256 "${binary_archive}" expected_digest)
    file(SIZE "${binary_archive}" expected_size)
    if(NOT schema EQUAL 1 OR NOT actual_version STREQUAL version
       OR NOT digest STREQUAL expected_digest OR NOT size EQUAL expected_size
       OR NOT download STREQUAL
           "https://github.com/example/DME/releases/download/1.0/DewralMapEditor-windows-x64.zip")
        message(FATAL_ERROR "The manifest does not describe the newly built package")
    endif()
    file(SHA256 "${source_archive}" source_digest)
    file(READ "${TEST_ROOT}/SHA256SUMS.txt" checksums)
    set(expected_checksums
        "${expected_digest}  DewralMapEditor-windows-x64.zip\n${source_digest}  DewralMapEditor-source.zip\n")
    if(NOT checksums STREQUAL expected_checksums)
        message(FATAL_ERROR "Release checksums disagree with the manifest or archives")
    endif()
endforeach()

execute_process(COMMAND "${CMAKE_COMMAND}"
    "-DRELEASE_ROOT=${TEST_ROOT}" "-DRELEASE_VERSION=invalid"
    -P "${SOURCE_ROOT}/cmake/CreateChecksums.cmake"
    RESULT_VARIABLE invalid_result OUTPUT_QUIET ERROR_QUIET)
if(invalid_result EQUAL 0)
    message(FATAL_ERROR "Invalid stable release versions must be rejected")
endif()
file(READ "${TEST_ROOT}/update-manifest.json" unchanged_manifest)
if(NOT unchanged_manifest STREQUAL manifest)
    message(FATAL_ERROR "Invalid metadata must not overwrite a valid manifest")
endif()

# A release must raise the version, or installed copies ignore it.
foreach(published IN ITEMS "1.2.2:accepted" "1.2.3:rejected" "1.2.10:rejected" "1.10.0:rejected")
    string(REGEX MATCH "^([^:]+):(.+)$" _ "${published}")
    set(published_version "${CMAKE_MATCH_1}")
    set(expected "${CMAKE_MATCH_2}")
    file(WRITE "${TEST_ROOT}/project/CMakeLists.txt" "project(DewralMapEditor VERSION 1.2.3 LANGUAGES C CXX)\n")
    file(WRITE "${TEST_ROOT}/project/published.json" "{\"version\": \"${published_version}\"}")
    execute_process(COMMAND "${CMAKE_COMMAND}"
        "-DSOURCE_ROOT=${TEST_ROOT}/project"
        "-DPUBLISHED_MANIFEST=${TEST_ROOT}/project/published.json"
        -P "${SOURCE_ROOT}/cmake/CheckReleaseVersion.cmake"
        RESULT_VARIABLE version_result OUTPUT_QUIET ERROR_QUIET)
    if(version_result EQUAL 0)
        set(actual "accepted")
    else()
        set(actual "rejected")
    endif()
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR "Version 1.2.3 after ${published_version} was ${actual}")
    endif()
endforeach()

# A development deployment can contain profiler preferences and diagnostic EXEs.
set(deployment "${TEST_ROOT}/deployment")
file(MAKE_DIRECTORY "${deployment}/profile-settings" "${deployment}/data/860")
file(WRITE "${deployment}/DME.exe" "application fixture")
file(WRITE "${deployment}/DMEUpdater.exe" "updater fixture")
file(WRITE "${deployment}/DME-startup-audit.exe" "diagnostic fixture")
file(WRITE "${deployment}/profile-settings/local.ini" "private-profile-path=fixture")
file(WRITE "${deployment}/data/860/Tibia.dat" "private client fixture")
file(WRITE "${deployment}/data/860/tilesets.json" "{}")
execute_process(COMMAND "${CMAKE_COMMAND}"
    "-DDEPLOYED_DIRECTORY=${deployment}"
    "-DRELEASE_ROOT=${TEST_ROOT}/portable"
    "-DSOURCE_ROOT=${SOURCE_ROOT}"
    -P "${SOURCE_ROOT}/cmake/CreateReleasePackage.cmake"
    RESULT_VARIABLE package_result OUTPUT_QUIET)
set(portable "${TEST_ROOT}/portable/DewralMapEditor-windows-x64")
if(NOT package_result EQUAL 0 OR NOT EXISTS "${portable}/DME.exe"
    OR NOT EXISTS "${portable}/DMEUpdater.exe"
    OR NOT EXISTS "${portable}/data/860/tilesets.json"
    OR EXISTS "${portable}/profile-settings"
    OR EXISTS "${portable}/DME-startup-audit.exe"
    OR EXISTS "${portable}/data/860/Tibia.dat")
    message(FATAL_ERROR "Portable package contains local diagnostic data or lost runtime files")
endif()
