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

## A unittest target will use an additional library
list(APPEND ADDITIONAL_LIBRARIES UnitTest_static) 

## USER_SECTION_START 4
## GUI driver of the UnitTest library (README, GUI testing): compiled into this exe only.
FetchContent_GetProperties(UnitTest SOURCE_DIR _unitTestDir)
include_directories("${_unitTestDir}/core/inc/gui")
list(APPEND ADDITONAL_SOURCES "${_unitTestDir}/core/src/gui/UnitTest_Gui.cpp")
add_compile_definitions(UNITTEST_GUI_ENABLED)
## Project files shared with CoreTests (unittests/fixtures).
add_compile_definitions(CS_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures")
## The core sources: TST_messagesPanel checks that every diagnostic code they emit has a message text (T-086).
get_filename_component(_coreDir "${CMAKE_CURRENT_SOURCE_DIR}/../../core" ABSOLUTE)
add_compile_definitions(CS_CORE_DIR="${_coreDir}")
## All test headers compile into main.cpp, one object file: it needs more sections than the MSVC default.
if(MSVC)
    add_compile_options(/bigobj)
endif()
## USER_SECTION_END

## Do not change the first 2 parameters             
##             Do not change      Do not change      
##                 V                  V
exampleMaster(${LIBRARY_NAME} ${LIB_PROFILE_DEFINE} ${QT_ENABLE} ${QT_DEPLOY} "${QT_MODULES}" "${ADDITONAL_SOURCES}" "${ADDITIONAL_LIBRARIES}" "${INSTALL_BIN_PATH}")

## USER_SECTION_START 5

## USER_SECTION_END
