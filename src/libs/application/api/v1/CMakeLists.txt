file(GLOB_RECURSE _src CONFIGURE_DEPENDS *.cpp *.h)
add_library(dssp_api_v1 STATIC ${_src})

set(_embedded_doc_sources
    "${DSSP_SOURCE_DIR}/docs/v1/api/openapi.json"
    "${DSSP_SOURCE_DIR}/docs/v1/implementation.md"
    "${DSSP_SOURCE_DIR}/docs/v1/api/protocol.md"
    "${DSSP_SOURCE_DIR}/docs/v1/architectures/diffsinger.md"
)
set(_embedded_doc_outputs
    "${CMAKE_CURRENT_BINARY_DIR}/generated/OpenApiSpecData.inc"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/ImplementationDocData.inc"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/ProtocolDocData.inc"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/DiffSingerDocData.inc"
)
foreach(_doc_source _doc_output IN ZIP_LISTS _embedded_doc_sources _embedded_doc_outputs)
    file(RELATIVE_PATH _doc_rel "${DSSP_SOURCE_DIR}" "${_doc_source}")
    add_custom_command(
        OUTPUT "${_doc_output}"
        COMMAND "${CMAKE_COMMAND}"
            "-DINPUT_FILE=${_doc_source}"
            "-DOUTPUT_FILE=${_doc_output}"
            -P "${DSSP_SOURCE_DIR}/cmake/EmbedFile.cmake"
        DEPENDS
            "${_doc_source}"
            "${DSSP_SOURCE_DIR}/cmake/EmbedFile.cmake"
        COMMENT "Embedding ${_doc_rel}"
        VERBATIM
    )
endforeach()
target_sources(dssp_api_v1 PRIVATE ${_embedded_doc_outputs})
target_include_directories(dssp_api_v1 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

target_compile_features(dssp_api_v1 PUBLIC cxx_std_23)
target_compile_definitions(dssp_api_v1 PRIVATE DSSP_PROGRAM_VERSION="${DSSP_VERSION}")
target_include_directories(dssp_api_v1 PUBLIC "$<BUILD_INTERFACE:${DSSP_BUILD_INCLUDE_DIR}>")
target_link_libraries(dssp_api_v1 PUBLIC dssp_arch dssp_http dssp_extraction PRIVATE dssp_media)

# Dispatch templates log through stdcorelib in their synchronized headers.
target_link_libraries(dssp_api_v1 PUBLIC stdcorelib::stdcorelib)

dssp_sync_include(dssp_api_v1 PREFIX dsspapiv1 FORCE)

dssp_add_translations(dssp_api_v1 "${CMAKE_CURRENT_SOURCE_DIR}/translations/errors" "${DSSP_RESOURCE_BUILD_DIR}/localization/errors/api_v1")
