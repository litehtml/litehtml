# nanosvg

Bundled copy of [nanosvg](https://github.com/memononen/nanosvg) by Mikko Mononen,
used by `container_cairo` to parse and rasterize inline `<svg>` images.

`nanosvg.h` and `nanosvgrast.h` are copied unmodified from the upstream repository.
The implementation is compiled once by `../nanosvg_impl.c`.

Licensed under the zlib license; see [LICENSE.txt](LICENSE.txt).
