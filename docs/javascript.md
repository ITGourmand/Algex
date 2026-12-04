# JavaScript and WebAssembly

`make web` compiles the library with Emscripten (≥ 4.0, with `-fwasm-exceptions`) into `.build/web/bin`:

| File | What it is |
|---|---|
| `algex.mjs`, `algex-api.mjs`, `algex-core.mjs`, `algex.d.mts`, `package.json` | the npm package: the WebAssembly is embedded in `algex-core.mjs`, so nothing has to be served beside it |
| `index.html`, `playground.css`, `playground.mjs` | the playground, to serve over HTTP |
| `algex-playground.html` | the same playground in one file, modules and WebAssembly inlined: it opens from the disk, without a server |

```sh
make web && python3 -m http.server -d .build/web/bin    # then open http://localhost:8000
npm install ./.build/web/bin                             # or the algex-*.tgz attached to a release
npm install algex                                        # from npm, once publishing is set up (see [Publishing](releasing.md#publishing))
```

The playground highlights the matches and lists their variables, checks a text line by line with the explanation of
each failure, generates examples and counter-examples, shows the compiled program and the warnings of the analysis,
and keeps the whole state in the address so that a link reproduces it. Each final release puts its single-file
playground on GitHub Pages: <https://itgourmand.github.io/Algex/>.

```js
import { loadAlgex, AlgexCompileError } from './algex.mjs';

const algex = await loadAlgex();
const pattern = algex.compile(String.raw`(?<n>\d+):(?<data>.{n}),`);
const match = pattern.search('xx 3:abc,5:hello,');
match.index, match[0], match.groups.data, match.variables.n;    // 3 '3:abc,' 'abc' 3
pattern.findAll('3:abc,5:hello,').length;                     // 2; also matchWhole, test, testWhole, explain, examples
pattern.dispose();                                             // or let the garbage collector release it
```

Matches look like those of `RegExp.prototype.exec` (an array with `index`, `groups`, `indices`), plus `end` and
`variables`; positions are UTF-16 indices, as everywhere in JavaScript. Integers beyond 2⁵³ come back as `BigInt`.

`compile(source, options)` takes `where` (the global condition) and the flags `ignoreCase`, `multiline`, `dotAll`,
`extended` and `unicode`. All are off by default except `unicode`: the text is read as characters
([the Unicode mode](syntax.md#1-the-base-classic-regexes)), and `{ unicode: false }` reads its UTF-8 bytes. The TypeScript declarations (`algex.d.mts`) document every
function, option and field, so editors show them on completion.
