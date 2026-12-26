idf_component_register(
    SRC_DIRS "src"
    INCLUDE_DIRS "src"
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE LUAI_MAXCCALLS=60)
