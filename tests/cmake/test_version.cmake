# SPDX-License-Identifier: MIT
# Copyright (c) 2024-2026 Mateus Cruz
# See LICENSE file for details
#
# cmake -P: the version a build reports, from the tag it was built for.

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/BatVersion.cmake)

function(expect project_version ref_type ref_name want)
    bat_version_from_tag(got "${project_version}" "${ref_type}" "${ref_name}")
    if(NOT got STREQUAL want)
        message(FATAL_ERROR "${ref_type} '${ref_name}' on ${project_version}: got '${got}', want '${want}'")
    endif()
endfunction()

expect(5.0.0 tag    v5.0.0-beta4 5.0.0-beta4)   # a beta says which
expect(5.0.0 tag    v5.0.0-rc.1  5.0.0-rc.1)
expect(5.0.0 tag    v5.0.0       5.0.0)         # the release itself
expect(5.0.0 branch main         5.0.0)         # not a tag
expect(5.0.0 ""     ""           5.0.0)         # a local build
expect(5.0.0 tag    v4.9.0-beta1 5.0.0)         # another version's tag
expect(5.0.0 tag    v5.0.01-beta 5.0.0)         # the dots are dots
message(STATUS "version from tag: ok")
