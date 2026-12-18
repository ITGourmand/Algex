#pragma once

namespace Algex {

// std::visit(Overloaded{[](const A&) {...}, [](const B&) {...}}, variant)
template <class... Visitors>
struct Overloaded : Visitors... {
    using Visitors::operator()...;
};

}
