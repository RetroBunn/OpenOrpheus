# OpenOrpheus on Linux (docs/linux.md): the engine as a library, and Speech
# Dispatcher's output module, with the engine in it, by which Orca speaks.
include(GNUInstallDirs)
find_package(Threads REQUIRED)

add_library(oo_linux STATIC files.c linux.c)
target_include_directories(oo_linux PUBLIC . ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(oo_linux PUBLIC oo_standalone_state oo_core Threads::Threads ${CMAKE_DL_LIBS}
                      PRIVATE oo_build_settings)
# the engine and the layer call each other
set(OO_LINUX_ENGINE -Wl,--start-group oo_linux oo_standalone_state oo_core -Wl,--end-group Threads::Threads
    ${CMAKE_DL_LIBS} m)

# libopenorpheus.so, the API of include/openorpheus/openorpheus.h. It stays
# loaded once it is: its engine's thread may still run (exports.c).
add_library(openorpheus SHARED exports.c)
target_include_directories(openorpheus PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(openorpheus PRIVATE ${OO_LINUX_ENGINE} oo_build_settings)
target_link_options(openorpheus PRIVATE -Wl,-z,nodelete -Wl,--no-undefined)
set_target_properties(openorpheus PROPERTIES VERSION 1.1 SOVERSION 1 LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# The module, one file: the server finds it by its name, sd_openorpheus.
add_executable(sd_openorpheus speechd/module.c speechd/voices.c speechd/text.c speechd/speaker.c)
target_link_libraries(sd_openorpheus PRIVATE ${OO_LINUX_ENGINE} oo_build_settings)
set_target_properties(sd_openorpheus PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# The voices and the languages' rules, where both find them: in
# share/openorpheus of a folder above them (files.c).
set(OO_DATA_FOLDER ${CMAKE_BINARY_DIR}/share/openorpheus)
set(OO_DATA_STAMP ${CMAKE_CURRENT_BINARY_DIR}/data.stamp)
add_custom_command(OUTPUT ${OO_DATA_STAMP}
                   COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/langsrc.py install ${CMAKE_SOURCE_DIR}/data
                           ${CMAKE_SOURCE_DIR}/languages ${OO_DATA_FOLDER}
                   COMMAND ${CMAKE_COMMAND} -E touch ${OO_DATA_STAMP}
                   DEPENDS ${OO_DATA_FILES}
                   COMMENT "Building the languages' rule files and copying the voices")
add_custom_target(openorpheus_data ALL DEPENDS ${OO_DATA_STAMP})

# Speaks through the library and captures its sound, as the Windows harness
# does, for tools/corpus.py. It gives the library its own time().
add_executable(orpheus_harness ${CMAKE_SOURCE_DIR}/tools/harness/linux_harness.c)
target_include_directories(orpheus_harness PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(orpheus_harness PRIVATE Threads::Threads ${CMAKE_DL_LIBS} oo_build_settings)
target_link_options(orpheus_harness PRIVATE -rdynamic)
set_target_properties(orpheus_harness PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
add_dependencies(orpheus_harness openorpheus openorpheus_data)

# The module's choices of voice and what it makes of messages; and the module
# itself on its pipes, as the server runs it.
add_executable(speechd_test ${CMAKE_SOURCE_DIR}/tests/unit/speechd_test.c speechd/voices.c speechd/text.c)
target_include_directories(speechd_test PRIVATE speechd)
target_link_libraries(speechd_test PRIVATE ${OO_LINUX_ENGINE} oo_build_settings)
set_target_properties(speechd_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
add_dependencies(speechd_test openorpheus_data)
add_test(NAME speechd_test COMMAND speechd_test)
add_test(NAME speechd_module COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_SOURCE_DIR}/tests/speechd_module.py
                                     $<TARGET_FILE:sd_openorpheus>)

# Where Speech Dispatcher looks for modules: a user's own folder (since 0.11),
# or the one it was built with, which its package names.
if(NOT DEFINED OO_SPEECHD_MODULES)
    string(FIND "${CMAKE_INSTALL_PREFIX}/" "$ENV{HOME}/" OO_AT)
    if(OO_AT EQUAL 0 AND NOT "$ENV{HOME}" STREQUAL "" AND NOT "$ENV{HOME}" STREQUAL "/")
        set(OO_FOLDER libexec/speech-dispatcher-modules)
    else()
        find_package(PkgConfig)
        if(PKG_CONFIG_FOUND)
            pkg_get_variable(OO_FOLDER speech-dispatcher modulebindir)
        endif()
        if(NOT OO_FOLDER)
            set(OO_FOLDER lib/speech-dispatcher-modules)
        endif()
    endif()
    set(OO_SPEECHD_MODULES ${OO_FOLDER}) # not kept: another prefix may come with another folder
endif()
message(STATUS "Speech Dispatcher's module goes to ${OO_SPEECHD_MODULES}")

install(TARGETS sd_openorpheus RUNTIME DESTINATION ${OO_SPEECHD_MODULES})
install(TARGETS openorpheus LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES ${CMAKE_SOURCE_DIR}/include/openorpheus/openorpheus.h
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/openorpheus)
install(DIRECTORY ${OO_DATA_FOLDER}/ DESTINATION ${CMAKE_INSTALL_DATADIR}/openorpheus)
install(FILES ${CMAKE_SOURCE_DIR}/LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/openorpheus)
install(FILES ${CMAKE_SOURCE_DIR}/NOTICE DESTINATION ${CMAKE_INSTALL_DATADIR}/openorpheus RENAME NOTICE-OpenOrpheus.txt)
