#include "Algex/Version.hpp"

#include <emscripten/bind.h>

#include <string>

// The bindings of the language itself are not written yet: the module only tells which library it was built from.
EMSCRIPTEN_BINDINGS(algex)
{
    emscripten::function("libraryVersion", +[] { return std::string(Algex::libraryVersion()); });
}
