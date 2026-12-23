A block of `a`, a block of `b`, then as many `a` as there were letters before:

```cpp
#include "Algex/Algex.hpp"
#include <print>

const auto sum = Algex::Pattern::compile("a{n}b{m}a{p}", "p == n + m");
sum->accepts("aabaaa");                  // true
std::print("{}", sum->explain("aabaa"));
```

```python
from algex import Pattern

sum = Pattern.compile("a{n}b{m}a{p}", "p == n + m")
sum.accepts("aabaaa")                    # True
print(sum.explain("aabaa"))
```

```js
import { Pattern } from 'algex';

const sum = Pattern.compile('a{n}b{m}a{p}', 'p == n + m');
sum.accepts('aabaaa');                   // true
console.log(sum.explain('aabaa'));
```
