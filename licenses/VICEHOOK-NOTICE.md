# Third-party material

## GTA VI NativeDB (CC BY 4.0)

`data/natives-1794606036.json` is the GTA VI NativeDB from
[ScriptHook VI](https://github.com/modpapi/scripthook-vi) (`nativedb/db/1794606036/native_table_full.json`,
commit `505c54a`), licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
(`data/LICENSE-nativedb`). It is included unchanged.

`sdk/inc/natives.h` and `src/native_table.inc` (the console's and tracer's name table) are adapted
from it: `tools/gen_natives.py` turns each entry into a C++ wrapper and a table row.
Names, ids, argument types and confidence come from that database; ViceHook binds each id to its
handler in the running game itself.

The licence covers only the rights its contributors hold in the database. It grants nothing over
GTA VI or other Rockstar Games / Take-Two material or trademarks.

No code from ScriptHook VI is used. `docs/SPAWNING.md` cites findings from its documentation, marked
*(SHVI)* there.

## MinHook (BSD 2-Clause)

ViceHook links [MinHook](https://github.com/TsudaKageyu/minhook) v1.3.3 by Tsuda Kageyu, fetched at
build time. Copyright (C) 2009-2017 Tsuda Kageyu. BSD 2-Clause licence; see its `LICENSE.txt`.

## Lua 5.4.7 (MIT)

ViceMenu.asi contains [Lua](https://www.lua.org) 5.4.7, fetched as source at build time and compiled unchanged (as
C++); the build's `lua.exe` is the stock interpreter from the same source. Its licence:

```
Copyright (C) 1994-2024 Lua.org, PUC-Rio.

Permission is hereby granted, free of charge, to any person obtaining
a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

## Game

ViceHook contains no game code, data or assets. It needs your own dump of the game and
[VIctory](https://github.com/trustno1-coder/VIctory-NVIDIA) to run it. GTA VI is a trademark of
Take-Two Interactive. This project is not affiliated with Rockstar Games, Take-Two, the VIctory
authors, or the authors of Script Hook V.
