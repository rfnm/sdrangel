project(rfnminput)

set(rfnminput_SOURCES
    rfnminput.cpp
    rfnminputplugin.cpp
    rfnminputsettings.cpp
    rfnminputwebapiadapter.cpp
    rfnminputthread.cpp
)

set(rfnminput_HEADERS
    rfnminput.h
    rfnminputplugin.h
    rfnminputsettings.h
    rfnminputwebapiadapter.h
    rfnminputthread.h
)

include_directories(
    ${CMAKE_SOURCE_DIR}/swagger/sdrangel/code/qt5/client
    ${LIBRFNM_INCLUDE_DIR}
)

if(NOT SERVER_MODE)
    set(rfnminput_SOURCES
        ${rfnminput_SOURCES}
        rfnminputgui.cpp

        rfnminputgui.ui
    )
    set(rfnminput_HEADERS
        ${rfnminput_HEADERS}
        rfnminputgui.h
    )

    set(TARGET_NAME ${PLUGINS_PREFIX}inputrfnm)
    set(TARGET_LIB "Qt::Widgets")
    set(TARGET_LIB_GUI "sdrgui")
    set(INSTALL_FOLDER ${INSTALL_PLUGINS_DIR})
else()
    set(TARGET_NAME ${PLUGINSSRV_PREFIX}inputrfnmsrv)
    set(TARGET_LIB "")
    set(TARGET_LIB_GUI "")
    set(INSTALL_FOLDER ${INSTALL_PLUGINSSRV_DIR})
endif()

if(NOT Qt6_FOUND)
    add_library(${TARGET_NAME} ${rfnminput_SOURCES})
else()
    qt_add_plugin(${TARGET_NAME} CLASS_NAME RFNMInputPlugin)
    target_sources(${TARGET_NAME} PRIVATE ${rfnminput_SOURCES})
endif()

if(NOT BUILD_SHARED_LIBS)
    set_property(GLOBAL APPEND PROPERTY STATIC_PLUGINS_PROPERTY ${TARGET_NAME})
endif()

target_link_libraries(${TARGET_NAME} PRIVATE
    Qt::Core
    ${TARGET_LIB}
    sdrbase
    ${TARGET_LIB_GUI}
    swagger
    ${LIBRFNM_LIBRARIES}
)

install(TARGETS ${TARGET_NAME} DESTINATION ${INSTALL_FOLDER})

# Install debug symbols
if (WIN32)
    install(FILES $<TARGET_PROPERTY:${TARGET_NAME},RUNTIME_OUTPUT_DIRECTORY>/${TARGET_NAME}stripped.pdb CONFIGURATIONS Release DESTINATION ${INSTALL_FOLDER} RENAME ${TARGET_NAME}.pdb )
    install(FILES $<TARGET_PDB_FILE:${TARGET_NAME}> CONFIGURATIONS Debug RelWithDebInfo DESTINATION ${INSTALL_FOLDER} )
endif()
