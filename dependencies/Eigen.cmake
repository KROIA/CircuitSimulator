## description: Eigen, header-only C++ template library for linear algebra (sparse LU of the network solver, T-025). MPL2.

# All credits go to the owner of the Eigen repository
function(dep LIBRARY_MACRO_NAME SHARED_LIB STATIC_LIB STATIC_PROFILE_LIB INCLUDE_PATHS)
    # Define the git repository and tag to download from
    set(LIB_NAME Eigen)
    set(LIB_MACRO_NAME EIGEN_LIBRARY_AVAILABLE)
    set(GIT_REPO https://gitlab.com/libeigen/eigen.git)
    set(GIT_TAG 3.4.0)

    # Header-only: download the sources but do not add Eigen's own CMakeLists.txt. As a subproject it would
    # configure its test, BLAS and LAPACK trees (with a Fortran probe) on every configure. A SOURCE_SUBDIR without
    # a CMakeLists.txt makes FetchContent_MakeAvailable() populate only (CMake 3.18+).
    # downloadExternalLibrary() has no SOURCE_SUBDIR parameter, so the content is declared here first (the first
    # declaration wins); the cached-source branch mirrors the one in downloadExternalLibrary().
    string(TOLOWER "${LIB_NAME}" _eigen_name_lower)
    if(DEFINED FETCHCONTENT_BASE_DIR AND EXISTS "${FETCHCONTENT_BASE_DIR}/${_eigen_name_lower}-src")
        FetchContent_Declare(${LIB_NAME}
            SOURCE_DIR "${FETCHCONTENT_BASE_DIR}/${_eigen_name_lower}-src"
            SOURCE_SUBDIR headers-only)
    else()
        FetchContent_Declare(${LIB_NAME}
            GIT_REPOSITORY ${GIT_REPO}
            GIT_TAG        ${GIT_TAG}
            GIT_SHALLOW    TRUE
            SOURCE_SUBDIR  headers-only)
    endif()
    FetchContent_MakeAvailable(${LIB_NAME})

    # No link target, only the include path. It lies inside the source tree (build/dependencies/cache), so it is
    # a build-interface path and never part of an exported interface.
    list(APPEND SHARED_LIB_DEPENDENCY "")
    list(APPEND STATIC_LIB_DEPENDENCY "")
    list(APPEND STATIC_PROFILE_LIB_DEPENDENCY "")
    list(APPEND ADDITIONAL_INCLUDE_PATHS "$<BUILD_INTERFACE:${${_eigen_name_lower}_SOURCE_DIR}>")

    downloadExternalLibrary()
endfunction()

dep(DEPENDENCY_NAME_MACRO
    DEPENDENCIES_FOR_SHARED_LIB
    DEPENDENCIES_FOR_STATIC_LIB
    DEPENDENCIES_FOR_STATIC_PROFILE_LIB
    DEPENDENCIES_INCLUDE_PATHS)
