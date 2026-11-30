# Wrapper component for the SquareLine Studio export in export/.
# SquareLine overwrites everything in export/ (including its own CMakeLists.txt,
# which ESP-IDF ignores); this file and idf_component.yml are hand-written.
# New export files are picked up on the next CMake reconfigure (idf.py reconfigure,
# or any build after a CMakeLists change).
file(GLOB_RECURSE UI_SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/export/*.c")

idf_component_register(
    SRCS ${UI_SOURCES}
    INCLUDE_DIRS "export")
