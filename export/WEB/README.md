# Algex for JavaScript

Regular expressions that can count, read numbers and check conditions: `a{n}b{n}c{n}`, a length followed by that many
bytes, `c == a + b` between captured numbers. The C++26 engine compiled to WebAssembly, for browsers and Node.js 18+.

```js
import { loadAlgex } from 'algex';

const algex = await loadAlgex();
const pattern = algex.compile(String.raw`(?<n>\d+):(?<data>.{n}),`);
const match = pattern.search('xx 3:abc,5:hello,');
match.index, match[0], match.groups.data, match.variables.n;    // 3 '3:abc,' 'abc' 3

const addition = algex.compile(String.raw`(?<a>\d+)\+(?<b>\d+)=(?<c>\d+)`, { where: 'c == a + b' });
addition.testWhole('12+30=42');                                 // true
addition.explain('12+30=43').report;                            // where and why it fails
```

- `test`, `testWhole`, `matchWhole`, `search`, `findAll`, `matchAll`, `explain`, `examples`, `counterExamples`;
  matches look like those of `RegExp.prototype.exec`, plus `end` and typed `variables`.
- The WebAssembly is embedded in the module: nothing to serve beside it. TypeScript types included.

Syntax, documentation and the C++, Python and command-line versions: <https://github.com/ITGourmand/Algex>.
Try it in the browser: <https://itgourmand.github.io/Algex/>.
