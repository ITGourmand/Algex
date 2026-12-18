#include "Testing.hpp"

int main(int argumentCount, char** arguments)
{
    return Testing::runRegisteredTests(argumentCount > 1 ? arguments[1] : "");
}
