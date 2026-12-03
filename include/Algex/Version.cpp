#include "Algex/Version.hpp"

#ifndef ALGEX_VERSION
#define ALGEX_VERSION "dev"
#endif

namespace Algex {

std::string_view libraryVersion()
{
    return ALGEX_VERSION;
}

}
