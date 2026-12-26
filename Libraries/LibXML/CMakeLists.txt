set(SOURCES
    Parser/Parser.cpp
    DOM/Node.cpp
)

ladybird_lib(LibXML xml EXPLICIT_SYMBOL_EXPORT)

find_package(LibXml2 REQUIRED)
# The static libxml2 we link on Windows is built with zlib support (gzread/gzclose/...).
find_package(ZLIB REQUIRED)
target_link_libraries(LibXML PRIVATE LibXml2::LibXml2 ZLIB::ZLIB)

# libxml2 is linked statically in the Windows 95 i686 build; its headers declare imported
# functions with __declspec(dllimport) unless LIBXML_STATIC is defined (libxml-2.0.pc does
# the same for static builds).
if (WIN32 AND LIBXML2_LIBRARY MATCHES "\\.a$")
    set_source_files_properties(Parser/Parser.cpp PROPERTIES COMPILE_DEFINITIONS LIBXML_STATIC)
endif()
