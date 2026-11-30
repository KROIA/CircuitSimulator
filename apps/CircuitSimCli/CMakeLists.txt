## 
## This file creates a new target exe with the given parameters
## Override any settings if needed.
## If any setting is not overriden, the default value from the library will be used.
##

## USER_SECTION_START 1

## USER_SECTION_END

## Override the QT_MODULES if you want to use other modules. 
#[[
set(QT_MODULES
    Core
    Widgets
    Gui
)
]]#


## USER_SECTION_START 2

## USER_SECTION_END

## Enable/disable QT
#set(QT_ENABLE ON)  

## Enable/disable QT deployment. If enabled, windeployqt will be called on the target
#set(QT_DEPLOY ON)    

## Set the target icon resource file
set(APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/AppIcon.rc")  # Set the icon for the application
list(APPEND ADDITONAL_SOURCES ${APP_ICON})               

## USER_SECTION_START 3

## USER_SECTION_END

list(APPEND ADDITIONAL_LIBRARIES ) 

## USER_SECTION_START 4

## USER_SECTION_END

## Do not change the first 2 parameters             
##             Do not change      Do not change      
##                 V                  V
exampleMaster(${LIBRARY_NAME} ${LIB_PROFILE_DEFINE} ${QT_ENABLE} ${QT_DEPLOY} "${QT_MODULES}" "${ADDITONAL_SOURCES}" "${ADDITIONAL_LIBRARIES}" "${INSTALL_BIN_PATH}")

## USER_SECTION_START 5
## Qt Qml in the build folder (T-202): the script runner (ScriptHost engine) needs Qt6Qml.dll. The build-tree windeployqt
## runs only for CircuitSim, the first exe of the shared bin dir, and deploys only what CircuitSim itself loads, so the
## CLI (and CoreTests/GuiTests, which run from the same folder) get the DLL here. The portable folder and the installer
## get it from windeployqt over CircuitSimCli.exe (tools/make_portable.cmake).
set(_cliTarget CircuitSimCli)	# the name exampleMaster gives the exe
if(${LIB_PROFILE_DEFINE})
    set(_cliTarget CircuitSimCli_profile)
endif()
if(TARGET ${QT_PACKAGE_NAME}::Qml AND TARGET ${_cliTarget})
    add_custom_command(TARGET ${_cliTarget} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${QT_PACKAGE_NAME}::Qml>" "$<TARGET_FILE_DIR:${_cliTarget}>"
        COMMENT "Copying Qt Qml next to ${_cliTarget}"
        VERBATIM)
endif()

## USER_SECTION_END
