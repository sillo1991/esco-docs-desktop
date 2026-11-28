# Gestore di copia di Esplora file (vedi copyhook.cpp): DLL senza Qt caricata da explorer.exe,
# registrata per l'utente da ESCO Docs (SolgestOrganizer::writeShellRegistration).
configure_file(copyhookconfig.h.in ${CMAKE_CURRENT_BINARY_DIR}/copyhookconfig.h @ONLY)
add_library(escodocs_copyhook MODULE copyhook.cpp copyhook.def)
target_include_directories(escodocs_copyhook PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_definitions(escodocs_copyhook PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(escodocs_copyhook PRIVATE shell32 user32 advapi32 ole32 uuid)
set_target_properties(escodocs_copyhook PROPERTIES PREFIX "" OUTPUT_NAME escodocs_copyhook)
install(TARGETS escodocs_copyhook DESTINATION ${KDE_INSTALL_BINDIR})
