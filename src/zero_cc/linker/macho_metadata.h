/**
 * @file macho_metadata.h
 * @brief LC_UUID / LC_BUILD_VERSION derivation for Mach-O images
 *        (Sprint 1608, split out of macho_writer.c for SIZ001).
 *
 * LC_BUILD_VERSION: platform macOS, minos from the driver's
 * Availability encoding (-mmacosx-version-min, 11.0 -> 110000),
 * defaulting to macOS 11.0, the first release whose dyld contract
 * this writer targets (LC_MAIN + dyld-info, no chained fixups).
 *
 * LC_UUID: ld64 mints a random UUID; ZeroCC derives one from the
 * image contents (FNV-1a over cpu, entry, section bytes, and symbol
 * names, expanded with splitmix64) so identical inputs produce
 * byte-identical images and distinct fixtures get distinct UUIDs.
 */

#ifndef ZERO_CC_LINKER_MACHO_METADATA_H
#define ZERO_CC_LINKER_MACHO_METADATA_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Version word major<<16|minor<<8|patch from Availability encoding. */
static inline uint32_t macho_build_version_word(int availability) {
    if (availability <= 0) return 11U << 16;
    uint32_t major = (uint32_t)availability / 10000U;
    uint32_t minor = ((uint32_t)availability / 100U) % 100U;
    uint32_t patch = (uint32_t)availability % 100U;
    return (major << 16) | (minor << 8) | patch;
}

static inline uint64_t macho_uuid_mix(uint64_t h, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static inline uint64_t macho_uuid_begin(uint32_t cpu, int is_dylib,
                                        uint32_t entry_offset,
                                        int version_min, size_t bss_size) {
    uint64_t h = 1469598103934665603ULL;
    h = macho_uuid_mix(h, &cpu, sizeof(cpu));
    h = macho_uuid_mix(h, &is_dylib, sizeof(is_dylib));
    h = macho_uuid_mix(h, &entry_offset, sizeof(entry_offset));
    h = macho_uuid_mix(h, &version_min, sizeof(version_min));
    h = macho_uuid_mix(h, &bss_size, sizeof(bss_size));
    return h;
}

static inline uint64_t macho_uuid_add_name(uint64_t h, const char *name) {
    return macho_uuid_mix(h, name, strlen(name) + 1);
}

static inline void macho_uuid_finish(uint64_t h, uint8_t uuid[16]) {
    for (int half = 0; half < 2; half++) {
        uint64_t z = h + 0x9E3779B97F4A7C15ULL * (uint64_t)(half + 1);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        z = z ^ (z >> 31);
        memcpy(uuid + half * 8, &z, 8);
    }
    uuid[6] = (uint8_t)((uuid[6] & 0x0F) | 0x50); /* name-based shape */
    uuid[8] = (uint8_t)((uuid[8] & 0x3F) | 0x80); /* RFC 4122 variant */
}

#endif /* ZERO_CC_LINKER_MACHO_METADATA_H */
