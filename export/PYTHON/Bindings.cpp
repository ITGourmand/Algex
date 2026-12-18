#include "Algex/Version.hpp"

#include <nanobind/nanobind.h>
#include <nanobind/stl/string_view.h>

// The bindings of the language itself are not written yet: the module only tells which library it was built from.
NB_MODULE(_algex, module)
{
    module.doc() = "Python bindings of Algex.";
    module.def("library_version", &Algex::libraryVersion, "The version of the Algex library inside this module.");
}
