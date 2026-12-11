#pragma once

namespace EmbeddedLocales {
#if defined(BLB_PACKED_LOCALES)
    extern const unsigned char packed[];
    extern const unsigned int packedSize;
#else
    struct File {
        const char* path;
        const unsigned char* data;
        unsigned int size;
    };
    extern const File files[];
    extern const unsigned int count;
#endif
}
