# SPDX-License-Identifier: MIT
# Copyright (c) 2024-2026 Mateus Cruz
# See LICENSE file for details
#
# The version the app reports. A tagged pre-release builds as what it is,
# "5.0.0-beta4", not "5.0.0": the updater compares this with the latest
# release, and a beta that called itself 5.0.0 was never offered the next beta
# (a pre-release is older than its release). The tag comes from GitHub Actions,
# which sets GITHUB_REF_TYPE and GITHUB_REF_NAME on every build of a tag; a tag
# that is not this version's ("v4.9.0" on a 5.0.0 tree) changes nothing.

function(bat_version_from_tag OUT project_version ref_type ref_name)
    set(version "${project_version}")
    if(ref_type STREQUAL "tag")
        string(REPLACE "." "\\." escaped "${project_version}")
        if(ref_name MATCHES "^v${escaped}(-[0-9A-Za-z.]+)$")
            set(version "${project_version}${CMAKE_MATCH_1}")
        endif()
    endif()
    set(${OUT} "${version}" PARENT_SCOPE)
endfunction()
