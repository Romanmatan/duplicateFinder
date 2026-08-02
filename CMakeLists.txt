cmake_minimum_required(VERSION 3.15)
project(DuplicateFinder VERSION 1.0.0 LANGUAGES CXX)

# C++17 standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile commands for clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Generate moc files automatically from Q_OBJECT headers
set(CMAKE_AUTOMOC ON)

# Find Qt5. Qt location is supplied via CMAKE_PREFIX_PATH on the command line
# (see README.md) or via the Qt5_DIR environment variable in CI.
find_package(Qt5 COMPONENTS Core Gui Widgets Concurrent REQUIRED)
find_package(Qt5LinguistTools REQUIRED)

# Source files
set(SOURCES
    main.cpp
    mainwindow.cpp
    filescanner.cpp
    duplicategroup.cpp
    resultdialog.cpp
)

set(HEADERS
    mainwindow.h
    filescanner.h
    duplicategroup.h
    resultdialog.h
)

# Create the executable
add_executable(${PROJECT_NAME} WIN32 ${SOURCES} ${HEADERS})

# Link Qt libraries
target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::Concurrent
)

# Compile translations (.ts -> .qm)
set(TS_FILES
    lang_en.ts
    lang_ru.ts
)
qt5_add_translation(QM_FILES ${TS_FILES})
# Ensure translations are compiled before the executable is linked
add_custom_target(translations ALL DEPENDS ${QM_FILES})
add_dependencies(${PROJECT_NAME} translations)

# Platform-specific settings
if(WIN32)
    # Windows-specific definitions
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        WIN32
        _WINDOWS
    )
    # Copy Qt DLLs to the build directory
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:Qt5::Core>"
        $<TARGET_FILE_DIR:${PROJECT_NAME}>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:Qt5::Gui>"
        $<TARGET_FILE_DIR:${PROJECT_NAME}>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:Qt5::Widgets>"
        $<TARGET_FILE_DIR:${PROJECT_NAME}>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:Qt5::Concurrent>"
        $<TARGET_FILE_DIR:${PROJECT_NAME}>
        COMMENT "Copying Qt5 DLLs to build directory"
    )
    # Copy Qt platform plugin (qwindows) to the build directory.
    # The plugin path is derived relative to the located Qt5::Gui target,
    # so it works for any Qt installation directory.
    get_target_property(QT5_GUI_LOCATION Qt5::Gui LOCATION)
    get_filename_component(QT5_BIN_DIR "${QT5_GUI_LOCATION}" DIRECTORY)
    get_filename_component(QT5_PLUGINS_DIR "${QT5_BIN_DIR}" DIRECTORY)
    set(QT5_QWINDOWS_DLL "${QT5_PLUGINS_DIR}/plugins/platforms/qwindows.dll")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
        $<TARGET_FILE_DIR:${PROJECT_NAME}>/plugins/platforms
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${QT5_QWINDOWS_DLL}"
        $<TARGET_FILE_DIR:${PROJECT_NAME}>/plugins/platforms
        COMMENT "Copying Qt5 plugins to build directory"
    )
    # Copy d.ico to the build directory
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/d.ico"
            "$<TARGET_FILE_DIR:${PROJECT_NAME}>/d.ico"
        COMMENT "Copying d.ico to build directory"
    )
    # Copy translation files to the executable directory
    foreach(QM_FILE ${QM_FILES})
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${QM_FILE}"
                "$<TARGET_FILE_DIR:${PROJECT_NAME}>/"
            COMMENT "Copying ${QM_FILE} to build directory"
        )
    endforeach()
endif()

# Install rules (optional)
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION bin)

# Test executable
set(TEST_SOURCES
    test/test_duplicate.cpp
    filescanner.cpp
    duplicategroup.cpp
)

add_executable(DuplicateFinderTest ${TEST_SOURCES})
target_link_libraries(DuplicateFinderTest PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::Concurrent
)
target_include_directories(DuplicateFinderTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Intermediate results test
set(INTERMEDIATE_TEST_SOURCES
    test/test_intermediate.cpp
    mainwindow.cpp
    resultdialog.cpp
    filescanner.cpp
    duplicategroup.cpp
)

add_executable(IntermediateTest ${INTERMEDIATE_TEST_SOURCES})
target_link_libraries(IntermediateTest PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::Concurrent
)
target_include_directories(IntermediateTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Enable CTest
enable_testing()
add_test(NAME DuplicateFinderTest COMMAND DuplicateFinderTest)
add_test(NAME IntermediateTest COMMAND IntermediateTest)
