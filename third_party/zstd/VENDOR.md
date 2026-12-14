# Zstandard (vendored)

World caches use the encoder and decoder. Embedded assets use the
decoder. BSD licensed (see `LICENSE`).

Upstream https://github.com/facebook/zstd release v1.5.7. From its
`build/single_file_libs/` run:

    ./create_single_file_library.sh
    sed -i.bak '/^#define ZSTD_MULTITHREAD$/d' zstd.c

Copy zstd.c, ../../lib/zstd.h and ../../lib/zstd_errors.h here.
Moppe already parallelizes cache files. Disabling Zstd's worker pool
also avoids introducing platform threading dependencies on UWP.
