# Kamil's version comes from the nearest "vX.Y.Z" git tag; the fourth number is the count of
# commits since that tag, so every new commit builds a newer Kamil (Kur / Güncelle compares them).
#
# Only the local repository is read (no network): on another PC, bring the tags along with the
# branch ("git fetch --tags" or "git pull --tags"). Without a tag (no .git, shallow clone, tags not
# fetched) the version falls back to KAMIL_FALLBACK_VERSION below with a warning.
#
# Sets KAMIL_VERSION_MAJOR/MINOR/PATCH/BUILD, KAMIL_VERSION_STRING and KAMIL_COMMIT.

set(KAMIL_FALLBACK_VERSION 2.0.0)

set(_kamil_describe "")
set(KAMIL_COMMIT "")
find_program(KAMIL_GIT git)
if(KAMIL_GIT AND EXISTS "${CMAKE_SOURCE_DIR}/.git")
    execute_process(COMMAND "${KAMIL_GIT}" describe --tags --long --match "v[0-9]*" HEAD
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                    OUTPUT_VARIABLE _kamil_describe OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND "${KAMIL_GIT}" rev-parse --short HEAD
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                    OUTPUT_VARIABLE KAMIL_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)

    # Configure again when HEAD moves (commit, pull, checkout) or tags change, so the version in
    # the exe never stays behind the checkout.
    execute_process(COMMAND "${KAMIL_GIT}" rev-parse --git-common-dir
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                    OUTPUT_VARIABLE _kamil_git_dir OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND "${KAMIL_GIT}" rev-parse --git-dir
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                    OUTPUT_VARIABLE _kamil_head_dir OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    foreach(_f "${_kamil_head_dir}/HEAD" "${_kamil_head_dir}/logs/HEAD" "${_kamil_git_dir}/packed-refs" "${_kamil_git_dir}/refs/tags")
        if(NOT IS_ABSOLUTE "${_f}")
            set(_f "${CMAKE_SOURCE_DIR}/${_f}")
        endif()
        if(EXISTS "${_f}")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_f}")
        endif()
    endforeach()
endif()

if(_kamil_describe MATCHES "^v([0-9]+)\\.([0-9]+)\\.([0-9]+)-([0-9]+)-g")
    set(KAMIL_VERSION_MAJOR ${CMAKE_MATCH_1})
    set(KAMIL_VERSION_MINOR ${CMAKE_MATCH_2})
    set(KAMIL_VERSION_PATCH ${CMAKE_MATCH_3})
    set(KAMIL_VERSION_BUILD ${CMAKE_MATCH_4})
else()
    string(REPLACE "." ";" _kamil_parts "${KAMIL_FALLBACK_VERSION}")
    list(GET _kamil_parts 0 KAMIL_VERSION_MAJOR)
    list(GET _kamil_parts 1 KAMIL_VERSION_MINOR)
    list(GET _kamil_parts 2 KAMIL_VERSION_PATCH)
    set(KAMIL_VERSION_BUILD 0)
    message(WARNING "Kamil: no vX.Y.Z git tag found (run \"git fetch --tags\"); "
                    "the version falls back to ${KAMIL_FALLBACK_VERSION}.")
endif()

set(KAMIL_VERSION_STRING "${KAMIL_VERSION_MAJOR}.${KAMIL_VERSION_MINOR}.${KAMIL_VERSION_PATCH}")
if(NOT KAMIL_VERSION_BUILD EQUAL 0)
    string(APPEND KAMIL_VERSION_STRING ".${KAMIL_VERSION_BUILD}")
endif()
