#include "Algex/Version.hpp"

#ifndef PROJECT_VERSION
#define PROJECT_VERSION "0.0.0"
#endif

namespace Algex {

std::string_view libraryVersion()
{
    return PROJECT_VERSION;
}

}
