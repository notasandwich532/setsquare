add_library(potrace STATIC
    potrace/curve.c
    potrace/decompose.c
    potrace/potracelib.c
    potrace/trace.c
)
set_target_properties(potrace PROPERTIES LINKER_LANGUAGE C AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

target_include_directories(potrace
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}  # consumers use #include <potrace/potracelib.h>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/potrace
)
# (No config.h: its sources include it only with HAVE_CONFIG_H.)
target_compile_definitions(potrace PRIVATE VERSION="1.16" HAVE_INTTYPES_H)  # (what its configure would say)

# Third-party code: keep it quiet so our own warnings stay readable.
if(MSVC)
    target_compile_options(potrace PRIVATE /W0)
    target_compile_definitions(potrace PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(potrace PRIVATE -w)
endif()
