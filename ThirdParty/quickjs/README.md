# QuickJS-NG (vendored)

- Upstream: https://github.com/quickjs-ng/quickjs
- Commit: 97251ae (2026-12-17), version 0.18.0
- License: MIT (see `LICENSE`)
- Files: engine core only (`quickjs`, `libregexp`, `libunicode`, `dtoa`), no CLI/libc modules.

Used by `api/sources/LxSourceEngine` to run 落雪音乐 API (LX) source scripts, which rely on
modern ECMAScript features (async/await, generators) that Qt's QJSEngine does not implement.
Built as the separate `quemusic_quickjs` static library from the root `CMakeLists.txt`.
