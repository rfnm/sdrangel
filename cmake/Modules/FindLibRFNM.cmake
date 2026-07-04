if(NOT LIBRFNM_FOUND)

  pkg_check_modules (LIBRFNM_PKG librfnm)

  find_path(LIBRFNM_INCLUDE_DIR
    NAMES librfnm/device.h
    HINTS ${RFNM_DIR}/include
          ${LIBRFNM_PKG_INCLUDE_DIRS}
    PATHS /usr/include
          /usr/local/include
  )

  find_library(LIBRFNM_LIBRARIES
    NAMES rfnm
    HINTS ${RFNM_DIR}/lib
          ${LIBRFNM_PKG_LIBRARY_DIRS}
    PATHS /usr/lib
          /usr/local/lib
  )

  if(LIBRFNM_INCLUDE_DIR AND LIBRFNM_LIBRARIES)
    set(LIBRFNM_FOUND TRUE CACHE INTERNAL "librfnm found")
    message(STATUS "Found librfnm: ${LIBRFNM_INCLUDE_DIR}, ${LIBRFNM_LIBRARIES}")
  else(LIBRFNM_INCLUDE_DIR AND LIBRFNM_LIBRARIES)
    set(LIBRFNM_FOUND FALSE CACHE INTERNAL "librfnm found")
    message(STATUS "librfnm not found.")
  endif(LIBRFNM_INCLUDE_DIR AND LIBRFNM_LIBRARIES)

  mark_as_advanced(LIBRFNM_INCLUDE_DIR LIBRFNM_LIBRARIES)

endif(NOT LIBRFNM_FOUND)
