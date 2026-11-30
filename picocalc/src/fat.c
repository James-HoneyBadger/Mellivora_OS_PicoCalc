/*
 * fat.c — FAT16/FAT32 filesystem driver for PicoCalc SD card
 *
 * Supports:
 *   - MBR partition table (reads first partition, or sector 0 if no MBR)
 *   - FAT16 and FAT32 (detected from BPB)
 *   - 8.3 file names (upper-case, space-padded)
 *   - VFAT long-filename lookup, listing, creation, rename, and delete
 *   - Subdirectory traversal
 *   - Sequential file reading
 *   - File creation, overwrite, and append
 *   - Rename (same directory), delete, mkdir
 *   - 2-slot FAT sector cache for read performance
 *   - SD block CRC16 validation
 *
 * NOT supported:
 *   - Multiple open files simultaneously
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "fat.h"
#include "sd.h"
#include "core/fatname.h"
#include "core/lfn.h"

/* Fed during long sector scans so bit-banged SD I/O cannot trip the
   firmware watchdog (provided by hardware/watchdog.h; stubbed in host
   tests). */
extern void watchdog_update(void);

/* ------------------------------------------------------------------
 * On-disk structures (little-endian, packed)
 * ------------------------------------------------------------------ */

#define MBR_SIGNATURE 0xAA55
#define FAT_ATTR_DIR 0x10
#define FAT_ATTR_VOLUME 0x08
#define FAT_EOC16 0xFFF8u
#define FAT_EOC32 0x0FFFFFF8u
#define DATA_START_TOK 0xFE /* SD data token — reuse name from sd.c scope */

/* MBR partition entry at offset 0x1BE */
typedef struct __attribute__((packed)) {
    uint8_t status;
    uint8_t chs_first[3];
    uint8_t type;
    uint8_t chs_last[3];
    uint32_t lba_first;
    uint32_t sector_count;
} mbr_part_t;

/* BIOS Parameter Block (common fields) */
typedef struct __attribute__((packed)) {
    uint8_t jmp[3];
    uint8_t oem[8];
    uint16_t bytes_per_sector;
    uint8_t sectors_per_cluster;
    uint16_t reserved_sectors;
    uint8_t num_fats;
    uint16_t root_entry_count; /* 0 for FAT32 */
    uint16_t total_sectors_16;
    uint8_t media_type;
    uint16_t fat_size_16; /* 0 for FAT32 */
    uint16_t sectors_per_track;
    uint16_t num_heads;
    uint32_t hidden_sectors;
    uint32_t total_sectors_32;
    /* FAT32 extended */
    uint32_t fat_size_32;
    uint16_t ext_flags;
    uint16_t fs_version;
    uint32_t root_cluster;
    uint16_t fs_info;
    uint16_t backup_boot;
    uint8_t reserved[12];
    uint8_t drive_number;
    uint8_t reserved1;
    uint8_t boot_sig;
    uint32_t volume_id;
    uint8_t volume_label[11];
    uint8_t fs_type[8];
} bpb_t;

/* 32-byte FAT directory entry */
typedef struct __attribute__((packed)) {
    uint8_t name[8];
    uint8_t ext[3];
    uint8_t attr;
    uint8_t reserved[8];
    uint16_t first_cluster_hi; /* FAT32 only */
    uint8_t mtime[2];
    uint8_t mdate[2];
    uint16_t first_cluster_lo;
    uint32_t file_size;
} dirent_t;

/* ------------------------------------------------------------------
 * Filesystem state
 * ------------------------------------------------------------------ */

static bool _mounted = false;
static bool _fat32 = false;
static uint32_t _part_lba = 0;      /* LBA of BPB sector             */
static uint32_t _fat_lba = 0;       /* LBA of FAT #1                 */
static uint32_t _root_lba = 0;      /* LBA of root dir (FAT16)       */
static uint32_t _data_lba = 0;      /* LBA of cluster 2              */
static uint32_t _root_cluster = 0;  /* root dir cluster (FAT32)      */
static uint8_t _spc = 0;            /* sectors per cluster           */
static uint16_t _root_entries = 0;  /* max root entries (FAT16)      */
static uint32_t _fat_size = 0;      /* FAT size in sectors           */
static uint32_t _cluster_count = 0; /* total data clusters           */

static uint8_t _sector_buf[512];

/* ------------------------------------------------------------------
 * 2-slot FAT sector cache (saves repeated SD reads on chain walks)
 * ------------------------------------------------------------------ */
#define FAT_CACHE_SLOTS 2

static struct {
    uint32_t lba;
    uint8_t data[512];
    bool valid;
} _fat_cache[FAT_CACHE_SLOTS];

static int _fat_cache_next = 0; /* round-robin replacement */

static void fat_cache_invalidate(void) {
    for (int i = 0; i < FAT_CACHE_SLOTS; i++)
        _fat_cache[i].valid = false;
}

/* Read a FAT sector, using cache when possible. */
static fat_result_t read_fat_sector(uint32_t lba, const uint8_t **out) {
    for (int i = 0; i < FAT_CACHE_SLOTS; i++) {
        if (_fat_cache[i].valid && _fat_cache[i].lba == lba) {
            *out = _fat_cache[i].data;
            return FAT_OK;
        }
    }
    /* Cache miss — load from SD into next slot */
    int slot = _fat_cache_next;
    _fat_cache_next = (_fat_cache_next + 1) % FAT_CACHE_SLOTS;
    if (sd_read_block(lba, _fat_cache[slot].data) != SD_OK) {
        _fat_cache[slot].valid = false;
        return FAT_ERR_IO;
    }
    _fat_cache[slot].lba = lba;
    _fat_cache[slot].valid = true;
    *out = _fat_cache[slot].data;
    return FAT_OK;
}

/* ------------------------------------------------------------------ */
/* Low-level helpers                                                    */
/* ------------------------------------------------------------------ */

static fat_result_t read_sector(uint32_t lba) {
    watchdog_update();
    for (int attempt = 0; attempt < 3; attempt++) {
        if (sd_read_block(lba, _sector_buf) == SD_OK) return FAT_OK;
        watchdog_update();
    }
    return FAT_ERR_IO;
}

static fat_result_t write_sector(uint32_t lba) {
    watchdog_update();
    if (sd_write_block(lba, _sector_buf) != SD_OK) return FAT_ERR_IO;
    return FAT_OK;
}

static uint32_t cluster_lba(uint32_t cluster) {
    return _data_lba + (uint32_t)(cluster - 2) * _spc;
}

static uint32_t fat_entry(uint32_t cluster) {
    /* Read the FAT sector that contains this cluster's entry (cached) */
    uint32_t offset, lba;
    uint32_t val = 0;
    const uint8_t *fat_data;
    if (_fat32) {
        offset = cluster * 4;
        lba = _fat_lba + offset / 512;
        if (read_fat_sector(lba, &fat_data) != FAT_OK) return 0x0FFFFFFF;
        uint32_t idx = offset % 512;
        val = (uint32_t)fat_data[idx];
        val |= (uint32_t)fat_data[idx + 1] << 8;
        val |= (uint32_t)fat_data[idx + 2] << 16;
        val |= (uint32_t)fat_data[idx + 3] << 24;
        val &= 0x0FFFFFFF;
    } else {
        offset = cluster * 2;
        lba = _fat_lba + offset / 512;
        if (read_fat_sector(lba, &fat_data) != FAT_OK) return 0xFFFF;
        uint32_t idx = offset % 512;
        val = (uint32_t)fat_data[idx];
        val |= (uint32_t)fat_data[idx + 1] << 8;
    }
    return val;
}

static bool is_eoc(uint32_t entry) {
    if (_fat32) return entry >= FAT_EOC32;
    return (uint16_t)entry >= (uint16_t)FAT_EOC16;
}

static bool is_pow2_u8(uint8_t v) {
    return v && ((v & (v - 1)) == 0);
}

static bool looks_like_bpb(const bpb_t *bpb) {
    uint32_t total = bpb->total_sectors_16 ? bpb->total_sectors_16 : bpb->total_sectors_32;
    uint32_t fat_size = bpb->fat_size_16 ? bpb->fat_size_16 : bpb->fat_size_32;

    if (bpb->bytes_per_sector != 512) return false;
    if (!is_pow2_u8(bpb->sectors_per_cluster)) return false;
    if (bpb->sectors_per_cluster > 128) return false;
    if (bpb->reserved_sectors == 0) return false;
    if (bpb->num_fats == 0 || bpb->num_fats > 4) return false;
    if (fat_size == 0) return false;
    if (total == 0) return false;
    return true;
}

static bool is_fat_partition_type(uint8_t type) {
    switch (type) {
    case 0x01: /* FAT12 */
    case 0x04: /* FAT16 <32M */
    case 0x06: /* FAT16 */
    case 0x0B: /* FAT32 CHS */
    case 0x0C: /* FAT32 LBA */
    case 0x0E: /* FAT16 LBA */
        return true;
    default:
        return false;
    }
}

/* ------------------------------------------------------------------
 * 8.3 name utilities
 * ------------------------------------------------------------------ */

/* Convert raw 8+3 fields to "NAME.EXT" or "NAME" (no trailing space). */
static void format_83(const uint8_t *name8, const uint8_t *ext3, char *out) {
    int i, len = 0;
    for (i = 0; i < 8; i++) {
        if (name8[i] == ' ') break;
        out[len++] = (char)name8[i];
    }
    /* Check if extension is non-empty */
    bool has_ext = false;
    for (i = 0; i < 3; i++)
        if (ext3[i] != ' ') {
            has_ext = true;
            break;
        }
    if (has_ext) {
        out[len++] = '.';
        for (i = 0; i < 3; i++) {
            if (ext3[i] == ' ') break;
            out[len++] = (char)ext3[i];
        }
    }
    out[len] = '\0';
}

/* ------------------------------------------------------------------
 * Directory iteration
 * ------------------------------------------------------------------ */

/*
 * Walk a directory (by cluster for FAT32, by fixed LBA for FAT16 root).
 * Calls visit() for every valid, non-deleted entry.
 * visit() returns true to continue, false to stop.
 */
typedef bool (*dir_visitor)(const dirent_t *e, const char *long_name, void *ctx);

typedef struct {
    dir_visitor visit;
    void *ctx;
    lfn_builder_t lfn;
} dir_walk_t;

/* Feed one entry. Returns false when iteration should stop. */
static bool walk_entry(dir_walk_t *w, const dirent_t *e) {
    if (e->name[0] == 0x00) return false; /* end of directory */
    if (e->name[0] == 0xE5) {
        lfn_reset(&w->lfn);
        return true;
    }
    if (e->attr == 0x0F) {
        (void)lfn_add_entry(&w->lfn, (const uint8_t *)e);
        return true;
    }
    if (e->attr & FAT_ATTR_VOLUME) {
        lfn_reset(&w->lfn);
        return true;
    }

    char long_name[LFN_MAX_CHARS + 1];
    bool has_long = lfn_finish(&w->lfn, (const uint8_t *)e, long_name, sizeof long_name);
    bool cont = w->visit(e, has_long ? long_name : NULL, w->ctx);
    lfn_reset(&w->lfn);
    return cont;
}

static fat_result_t walk_dir(uint32_t cluster, bool is_root16, dir_visitor visit, void *ctx) {
    dir_walk_t w = {.visit = visit, .ctx = ctx};
    lfn_reset(&w.lfn);

    if (is_root16) {
        uint32_t max_sectors = (_root_entries * 32 + 511) / 512;
        for (uint32_t sector = 0; sector < max_sectors; sector++) {
            fat_result_t r = read_sector(_root_lba + sector);
            if (r != FAT_OK) return r;
            for (int i = 0; i < 512 / 32; i++) {
                const dirent_t *e = (const dirent_t *)(_sector_buf + i * 32);
                if (!walk_entry(&w, e)) return FAT_OK;
            }
        }
        return FAT_OK;
    }

    uint32_t cur = cluster;
    uint32_t chain_steps = 0;
    while (cur && !is_eoc(cur)) {
        if (++chain_steps > _cluster_count + 2) return FAT_ERR_IO; /* circular chain */
        uint32_t lba = cluster_lba(cur);
        for (uint32_t sector = 0; sector < _spc; sector++) {
            fat_result_t r = read_sector(lba + sector);
            if (r != FAT_OK) return r;
            for (int i = 0; i < 512 / 32; i++) {
                const dirent_t *e = (const dirent_t *)(_sector_buf + i * 32);
                if (!walk_entry(&w, e)) return FAT_OK;
            }
        }
        cur = fat_entry(cur);
    }
    return FAT_OK;
}

/* ------------------------------------------------------------------
 * Path resolution
 * ------------------------------------------------------------------ */

typedef struct {
    uint8_t name8[8];
    uint8_t ext3[3];
    const char *component;
    bool allow_short;
    bool found_long;
    bool found_short;
    dirent_t result;
    dirent_t short_result;
} find_ctx_t;

/* True when a component can only be an 8.3 name (so a short-name match is
   authoritative and we can stop scanning). */
static bool component_is_83(const char *c) {
    int name_len = 0;
    int ext_len = 0;
    bool dot = false;

    for (; *c; c++) {
        if (*c == ' ') return false;
        if (*c == '.') {
            if (dot) return false;
            dot = true;
            continue;
        }
        if (dot) {
            if (++ext_len > 3) return false;
        } else {
            if (++name_len > 8) return false;
        }
    }
    return name_len > 0;
}

static bool ci_equal(const char *a, const char *b) {
    while (*a && *b) {
        if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool find_visitor(const dirent_t *e, const char *long_name, void *ctx) {
    find_ctx_t *f = (find_ctx_t *)ctx;

    if (long_name && f->component && ci_equal(long_name, f->component)) {
        f->found_long = true;
        f->result = *e;
        return false; /* stop */
    }

    if (f->allow_short && memcmp(e->name, f->name8, 8) == 0 && memcmp(e->ext, f->ext3, 3) == 0) {
        f->found_short = true;
        f->short_result = *e;
        return false; /* 8.3 names are unique; no better later match */
    }
    return true;
}

/*
 * Resolve a path like "/FOO/BAR.TXT" or "/My Long File.txt" to a directory
 * entry. Returns FAT_OK and fills *out on success. Components are matched
 * against VFAT long names first, then against the 8.3 name.
 */
static fat_result_t resolve_path(const char *path, dirent_t *out) {
    /* Start at root */
    uint32_t cur_cluster = _root_cluster;
    bool is_root16 = !_fat32;

    /* Skip leading '/' */
    while (*path == '/')
        path++;

    if (*path == '\0') return FAT_ERR_NOTFOUND; /* root itself, not a file */

    char component[LFN_MAX_CHARS + 1];
    while (*path) {
        /* Extract next component */
        int ci = 0;
        while (*path && *path != '/' && ci < LFN_MAX_CHARS)
            component[ci++] = *path++;
        component[ci] = '\0';
        while (*path == '/')
            path++;

        find_ctx_t f;
        memset(&f, 0, sizeof f);
        (void)fat_make_83(component, f.name8, f.ext3);
        f.component = component;
        f.allow_short = component_is_83(component);

        fat_result_t r = walk_dir(cur_cluster, is_root16, find_visitor, &f);
        if (r != FAT_OK) return r;

        if (!f.found_long) {
            if (!f.found_short) return FAT_ERR_NOTFOUND;
            f.result = f.short_result;
        }

        if (*path == '\0') {
            /* Last component — this is what we want */
            *out = f.result;
            return FAT_OK;
        }

        /* Must be a directory to descend */
        if (!(f.result.attr & FAT_ATTR_DIR)) return FAT_ERR_NOTFILE;

        cur_cluster = ((uint32_t)f.result.first_cluster_hi << 16) | f.result.first_cluster_lo;
        is_root16 = false;
    }
    return FAT_ERR_NOTFOUND;
}

/* ------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------ */

fat_result_t fat_mount(void) {
    _mounted = false;
    fat_cache_invalidate();

    if (sd_init() != SD_OK) return FAT_ERR_IO;

    /* Read sector 0 — could be a raw FAT boot sector or an MBR. */
    if (read_sector(0) != FAT_OK) return FAT_ERR_IO;

    uint16_t sig = (uint16_t)(_sector_buf[510]) | (uint16_t)(_sector_buf[511] << 8);

    _part_lba = 0;
    const bpb_t *bpb = (const bpb_t *)_sector_buf;

    /* Prefer a directly valid BPB at LBA 0. */
    if (!looks_like_bpb(bpb) && sig == MBR_SIGNATURE) {
        mbr_part_t parts[4];
        memcpy(parts, _sector_buf + 446, sizeof parts);
        bool found = false;

        for (int i = 0; i < 4; i++) {
            if (!is_fat_partition_type(parts[i].type)) continue;
            if (parts[i].lba_first == 0) continue;
            if (read_sector(parts[i].lba_first) != FAT_OK) continue;

            bpb = (const bpb_t *)_sector_buf;
            if (looks_like_bpb(bpb)) {
                _part_lba = parts[i].lba_first;
                found = true;
                break;
            }
        }

        if (!found) return FAT_ERR_UNSUPPORTED;
    }

    bpb = (const bpb_t *)_sector_buf;
    if (!looks_like_bpb(bpb)) return FAT_ERR_UNSUPPORTED;

    _spc = bpb->sectors_per_cluster;

    uint32_t fat_size = bpb->fat_size_16 ? bpb->fat_size_16 : bpb->fat_size_32;
    _fat_size = fat_size;
    _fat_lba = _part_lba + bpb->reserved_sectors;

    uint32_t root_sectors = ((uint32_t)bpb->root_entry_count * 32 + 511) / 512;
    _root_lba = _fat_lba + (uint32_t)bpb->num_fats * fat_size;
    _data_lba = _root_lba + root_sectors;
    _root_entries = bpb->root_entry_count;

    /* Determine FAT type by cluster count */
    uint32_t total = bpb->total_sectors_16 ? bpb->total_sectors_16 : bpb->total_sectors_32;
    uint32_t data_sectors = total - (_root_lba - _part_lba) - root_sectors;
    uint32_t cluster_count = data_sectors / _spc;
    _cluster_count = cluster_count;

    if (cluster_count >= 65525) {
        _fat32 = true;
        _root_cluster = bpb->root_cluster;
    } else {
        _fat32 = false;
        _root_cluster = 0;
    }

    _mounted = true;
    return FAT_OK;
}

/* Context for fat_ls */
typedef struct {
    fat_ls_cb cb;
    void *ctx;
} ls_ctx_t;

static bool ls_visitor(const dirent_t *e, const char *long_name, void *ctx) {
    (void)long_name;
    ls_ctx_t *lc = (ls_ctx_t *)ctx;
    char name[13];
    format_83(e->name, e->ext, name);
    lc->cb(name, e->file_size, !!(e->attr & FAT_ATTR_DIR), lc->ctx);
    return true; /* always continue */
}

typedef struct {
    fat_ls_ex_cb cb;
    void *ctx;
} ls_ex_ctx_t;

static bool ls_ex_visitor(const dirent_t *e, const char *long_name, void *ctx) {
    ls_ex_ctx_t *lc = (ls_ex_ctx_t *)ctx;
    char short_name[13];
    format_83(e->name, e->ext, short_name);
    lc->cb(short_name, long_name, e->file_size, !!(e->attr & FAT_ATTR_DIR), lc->ctx);
    return true;
}

static fat_result_t walk_path(const char *path, dir_visitor visit, void *ctx) {
    if (!_mounted) return FAT_ERR_NOTMOUNTED;

    uint32_t cluster = _root_cluster;
    bool root16 = !_fat32;

    if (path && *path && strcmp(path, "/") != 0) {
        dirent_t e;
        fat_result_t r = resolve_path(path, &e);
        if (r != FAT_OK) return r;
        if (!(e.attr & FAT_ATTR_DIR)) return FAT_ERR_NOTFILE;
        cluster = ((uint32_t)e.first_cluster_hi << 16) | e.first_cluster_lo;
        root16 = false;
    }

    return walk_dir(cluster, root16, visit, ctx);
}

fat_result_t fat_ls(const char *path, fat_ls_cb cb, void *ctx) {
    ls_ctx_t lc = {cb, ctx};
    return walk_path(path, ls_visitor, &lc);
}

fat_result_t fat_ls_ex(const char *path, fat_ls_ex_cb cb, void *ctx) {
    ls_ex_ctx_t lc = {cb, ctx};
    return walk_path(path, ls_ex_visitor, &lc);
}

fat_result_t fat_open(const char *path, fat_file_t *f) {
    if (!_mounted) return FAT_ERR_NOTMOUNTED;

    dirent_t e;
    fat_result_t r = resolve_path(path, &e);
    if (r != FAT_OK) return r;
    if (e.attr & FAT_ATTR_DIR) return FAT_ERR_NOTFILE;

    f->first_cluster = ((uint32_t)e.first_cluster_hi << 16) | e.first_cluster_lo;
    f->size = e.file_size;
    f->cur_cluster = f->first_cluster;
    f->cur_offset = 0;
    return FAT_OK;
}

int32_t fat_read(fat_file_t *f, void *buf, uint32_t n) {
    if (!_mounted) return FAT_ERR_NOTMOUNTED;
    if (f->cur_offset >= f->size) return FAT_ERR_EOF;

    uint8_t *dst = (uint8_t *)buf;
    uint32_t remain = f->size - f->cur_offset;
    if (n > remain) n = remain;
    if (n == 0) return 0;

    uint32_t bytes_read = 0;
    uint32_t cluster_bytes = (uint32_t)_spc * 512;

    while (bytes_read < n) {
        if (f->cur_cluster < 2 || is_eoc(f->cur_cluster)) break;

        uint32_t pos_in_cluster = f->cur_offset % cluster_bytes;
        uint32_t sector_in_cluster = pos_in_cluster / 512;
        uint32_t pos_in_sector = pos_in_cluster % 512;

        uint32_t lba = cluster_lba(f->cur_cluster) + sector_in_cluster;
        if (read_sector(lba) != FAT_OK) return FAT_ERR_IO;

        uint32_t avail = 512 - pos_in_sector;
        uint32_t take = n - bytes_read;
        if (take > avail) take = avail;

        memcpy(dst + bytes_read, _sector_buf + pos_in_sector, take);
        bytes_read += take;
        f->cur_offset += take;

        /* Advance cluster if we hit the cluster boundary */
        if ((f->cur_offset % cluster_bytes) == 0) {
            f->cur_cluster = fat_entry(f->cur_cluster);
        }
    }

    return (int32_t)bytes_read;
}

fat_result_t fat_get_usage(fat_usage_t *out) {
    if (!out) return FAT_ERR_IO;
    memset(out, 0, sizeof *out);
    out->mounted = _mounted;
    if (!_mounted) return FAT_ERR_NOTMOUNTED;

    out->fat32 = _fat32;
    out->bytes_per_sector = 512;
    out->sectors_per_cluster = _spc;
    out->cluster_count = _cluster_count;

    uint32_t free_clusters = 0;
    uint32_t used_clusters = 0;
    uint32_t entries_per_sector = _fat32 ? (512 / 4) : (512 / 2);

    for (uint32_t sector = 0; sector < _fat_size; sector++) {
        fat_result_t r = read_sector(_fat_lba + sector);
        if (r != FAT_OK) return r;

        for (uint32_t i = 0; i < entries_per_sector; i++) {
            uint32_t cluster = sector * entries_per_sector + i;
            if (cluster < 2 || cluster >= _cluster_count + 2) continue;

            uint32_t val = 0;
            if (_fat32) {
                memcpy(&val, _sector_buf + i * 4, 4);
                val &= 0x0FFFFFFF;
            } else {
                uint16_t v16;
                memcpy(&v16, _sector_buf + i * 2, 2);
                val = v16;
            }

            if (val == 0) free_clusters++;
            else
                used_clusters++;
        }
    }

    out->free_clusters = free_clusters;
    out->used_clusters = used_clusters;

    uint64_t cluster_bytes_u64 = (uint64_t)_spc * 512ULL;
    out->total_bytes = (uint64_t)_cluster_count * cluster_bytes_u64;
    out->used_bytes = (uint64_t)used_clusters * cluster_bytes_u64;
    out->free_bytes = (uint64_t)free_clusters * cluster_bytes_u64;
    return FAT_OK;
}

const char *fat_result_str(fat_result_t r) {
    switch (r) {
    case FAT_OK:
        return "OK";
    case FAT_ERR_IO:
        return "I/O error";
    case FAT_ERR_NOTFOUND:
        return "not found";
    case FAT_ERR_NOTMOUNTED:
        return "not mounted";
    case FAT_ERR_NOTFILE:
        return "not a file";
    case FAT_ERR_EOF:
        return "end of file";
    case FAT_ERR_EXISTS:
        return "already exists";
    case FAT_ERR_NOSPC:
        return "no space left";
    case FAT_ERR_RDONLY:
        return "read-only";
    case FAT_ERR_NOTEMPTY:
        return "directory not empty";
    case FAT_ERR_UNSUPPORTED:
        return "unsupported filesystem; use FAT32";
    case FAT_ERR_NAMETOOLONG:
        return "name too long (8.3)";
    default:
        return "unknown";
    }
}

/* ------------------------------------------------------------------
 * Write helpers
 * ------------------------------------------------------------------ */

/* Write one FAT entry (FAT16 or FAT32) for the given cluster. */
static fat_result_t write_fat_entry(uint32_t cluster, uint32_t value) {
    fat_cache_invalidate(); /* invalidate cache before modifying FAT */
    uint32_t offset, lba;
    if (_fat32) {
        offset = cluster * 4;
        lba = _fat_lba + offset / 512;
        fat_result_t r = read_sector(lba);
        if (r != FAT_OK) return r;
        uint32_t idx = offset % 512;
        /* Preserve top 4 bits (reserved) */
        uint32_t old;
        memcpy(&old, _sector_buf + idx, 4);
        value = (value & 0x0FFFFFFF) | (old & 0xF0000000);
        memcpy(_sector_buf + idx, &value, 4);
    } else {
        offset = cluster * 2;
        lba = _fat_lba + offset / 512;
        fat_result_t r = read_sector(lba);
        if (r != FAT_OK) return r;
        uint32_t idx = offset % 512;
        uint16_t v16 = (uint16_t)value;
        memcpy(_sector_buf + idx, &v16, 2);
    }
    /* Write to all FAT copies */
    fat_result_t r = write_sector(lba);
    if (r != FAT_OK) return r;
    /* Also update FAT2 (offset by _fat_size sectors) */
    r = read_sector(lba); /* re-read to flush cache */
    (void)r;
    if (sd_write_block(lba + _fat_size, _sector_buf) != SD_OK) return FAT_ERR_IO;
    return FAT_OK;
}

/*
 * Scan FAT for a free cluster (value == 0).
 * Returns the cluster number or 0 on failure.
 */
static uint32_t alloc_cluster(void) {
    if (!_mounted) return 0;

    uint32_t total_lba = _fat_lba + _fat_size;
    uint32_t sector;

    for (sector = _fat_lba; sector < _fat_lba + _fat_size; sector++) {
        if (read_sector(sector) != FAT_OK) return 0;
        uint32_t entries = _fat32 ? 512 / 4 : 512 / 2;
        for (uint32_t i = 0; i < entries; i++) {
            uint32_t cluster = (sector - _fat_lba) * entries + i;
            if (cluster < 2) continue;
            uint32_t val = 0;
            if (_fat32) {
                memcpy(&val, _sector_buf + i * 4, 4);
                val &= 0x0FFFFFFF;
            } else {
                uint16_t v16;
                memcpy(&v16, _sector_buf + i * 2, 2);
                val = v16;
            }
            if (val == 0) {
                /* Mark as EOC */
                uint32_t eoc = _fat32 ? 0x0FFFFFFF : 0xFFFF;
                if (write_fat_entry(cluster, eoc) != FAT_OK) return 0;
                return cluster;
            }
        }
    }
    (void)total_lba;
    return 0; /* full */
}

/* Release an entire cluster chain starting at 'start'. */
static fat_result_t free_cluster_chain(uint32_t start) {
    uint32_t cur = start;
    while (cur >= 2 && !is_eoc(cur)) {
        uint32_t next = fat_entry(cur);
        fat_result_t r = write_fat_entry(cur, 0);
        if (r != FAT_OK) return r;
        cur = next;
    }
    return FAT_OK;
}

/*
 * Resolve path to the parent directory cluster and final component name.
 * Returns FAT_OK and fills the parent directory outputs plus component[].
 */
static fat_result_t resolve_parent(const char *path, uint32_t *parent_cluster,
                                   bool *parent_is_root16, char component[LFN_MAX_CHARS + 1]) {
    /* Find the last '/' */
    const char *last_slash = path;
    const char *p = path;
    while (*p) {
        if (*p == '/') last_slash = p;
        p++;
    }

    /* Parent path */
    if (last_slash == path || (last_slash == path + 1 && path[0] == '/')) {
        /* Parent is root */
        *parent_cluster = _root_cluster;
        *parent_is_root16 = !_fat32;
    } else {
        /* Temporarily null-terminate */
        char parent_path[256];
        size_t plen = (size_t)(last_slash - path);
        if (plen >= sizeof parent_path) return FAT_ERR_NOTFOUND;
        memcpy(parent_path, path, plen);
        parent_path[plen] = '\0';

        dirent_t pe;
        fat_result_t r = resolve_path(parent_path, &pe);
        if (r != FAT_OK) return r;
        if (!(pe.attr & FAT_ATTR_DIR)) return FAT_ERR_NOTFILE;
        *parent_cluster = ((uint32_t)pe.first_cluster_hi << 16) | pe.first_cluster_lo;
        *parent_is_root16 = false;
    }

    /* Component = everything after last '/' */
    const char *comp = last_slash + 1;
    if (*comp == '\0') return FAT_ERR_NOTFOUND;
    size_t clen = strlen(comp);
    if (clen >= LFN_MAX_CHARS + 1) return FAT_ERR_NAMETOOLONG;
    memcpy(component, comp, clen + 1);
    return FAT_OK;
}

/*
 * Convert a character to its valid 8.3 form. Characters outside the FAT 8.3
 * set are replaced with '_'.
 */
static uint8_t sanitize_83(uint8_t c) {
    uint8_t u = (uint8_t)toupper((int)c);
    if ((u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9')) return u;
    switch (u) {
    case '$':
    case '%':
    case '\'':
    case '-':
    case '_':
    case '@':
    case '~':
    case '`':
    case '!':
    case '(':
    case ')':
    case '{':
    case '}':
    case '^':
    case '#':
    case '&':
        return u;
    default:
        return '_';
    }
}

/* True when a component can be stored directly as an 8.3 name (single dot,
   at most 8 name / 3 extension characters, all from the valid 8.3 set). */
static bool component_fits_83(const char *c) {
    if (!component_is_83(c)) return false;
    for (; *c; c++) {
        if (*c == '.') continue;
        if (sanitize_83((uint8_t)*c) != (uint8_t)toupper((unsigned char)*c)) return false;
    }
    return true;
}

/* Does any non-deleted directory entry already use this 8.3 name? The
   excluded name (the entry being renamed) is ignored. */
static bool short_name_exists(uint32_t dir_cluster, bool is_root16, const uint8_t name8[8],
                              const uint8_t ext3[3], const uint8_t *exclude_name8,
                              const uint8_t *exclude_ext3) {
    bool excluded = exclude_name8 && exclude_ext3 && memcmp(name8, exclude_name8, 8) == 0 &&
                    memcmp(ext3, exclude_ext3, 3) == 0;

    if (is_root16) {
        uint32_t max_sectors = (_root_entries * 32 + 511) / 512;
        for (uint32_t s = 0; s < max_sectors; s++) {
            if (read_sector(_root_lba + s) != FAT_OK) return true; /* be conservative */
            for (int i = 0; i < 16; i++) {
                const dirent_t *de = (const dirent_t *)(_sector_buf + i * 32);
                if (de->name[0] == 0x00) return false;
                if (de->name[0] == 0xE5) continue;
                if (de->attr == 0x0F) continue;
                if (memcmp(de->name, name8, 8) == 0 && memcmp(de->ext, ext3, 3) == 0)
                    if (!excluded) return true;
            }
        }
        return false;
    }

    uint32_t cur = dir_cluster;
    uint32_t steps = 0;
    while (cur >= 2 && !is_eoc(cur)) {
        if (++steps > _cluster_count + 2) return true;
        uint32_t lba = cluster_lba(cur);
        for (uint32_t s = 0; s < _spc; s++) {
            if (read_sector(lba + s) != FAT_OK) return true;
            for (int i = 0; i < 16; i++) {
                const dirent_t *de = (const dirent_t *)(_sector_buf + i * 32);
                if (de->name[0] == 0x00) return false;
                if (de->name[0] == 0xE5) continue;
                if (de->attr == 0x0F) continue;
                if (memcmp(de->name, name8, 8) == 0 && memcmp(de->ext, ext3, 3) == 0)
                    if (!excluded) return true;
            }
        }
        cur = fat_entry(cur);
    }
    return false;
}

/*
 * Produce the 8.3 name to store for `component`. When the component fits the
 * 8.3 scheme it is used verbatim; otherwise a unique "BASIS~n" alias is
 * generated and `*needs_lfn` is set so callers also write VFAT LFN entries.
 */
static fat_result_t make_short_alias(uint32_t dir_cluster, bool is_root16, const char *component,
                                     uint8_t name8[8], uint8_t ext3[3],
                                     const uint8_t *exclude_name8, const uint8_t *exclude_ext3,
                                     bool *needs_lfn) {
    if (component_fits_83(component)) {
        (void)fat_make_83(component, name8, ext3);
        *needs_lfn = false;
        return FAT_OK;
    }
    *needs_lfn = true;

    uint8_t base[6];
    int bn = 0;
    const char *p = component;
    while (*p && *p != '.' && bn < 6)
        base[bn++] = sanitize_83((uint8_t)*p++);
    while (*p && *p != '.')
        p++;
    if (*p == '.') p++;
    int ei = 0;
    while (*p && ei < 3)
        ext3[ei++] = sanitize_83((uint8_t)*p++);
    while (ei < 3)
        ext3[ei++] = ' ';
    if (bn == 0) base[bn++] = 'F';

    for (int n = 1; n <= 999; n++) {
        int digits = n >= 100 ? 3 : n >= 10 ? 2 : 1;
        int keep = 7 - digits; /* so the name is keep + '~' + digits == 8 */
        if (keep > bn) keep = bn;
        if (keep < 1) keep = 1;

        memset(name8, ' ', 8);
        int pos = 0;
        for (int i = 0; i < keep; i++)
            name8[pos++] = base[i];
        name8[pos++] = '~';
        char digits_buf[4];
        int num = n;
        for (int d = digits - 1; d >= 0; d--) {
            digits_buf[d] = (char)('0' + (num % 10));
            num /= 10;
        }
        for (int d = 0; d < digits; d++)
            name8[pos++] = (uint8_t)digits_buf[d];

        if (!short_name_exists(dir_cluster, is_root16, name8, ext3, exclude_name8, exclude_ext3))
            return FAT_OK;
    }
    return FAT_ERR_NOSPC;
}

/* Write one 32-byte directory entry at (lba, index). */
static fat_result_t write_entry_at(uint32_t lba, int idx, const uint8_t entry[32]) {
    if (read_sector(lba) != FAT_OK) return FAT_ERR_IO;
    memcpy(_sector_buf + idx * 32, entry, 32);
    return write_sector(lba);
}

/* Mark one 32-byte directory entry at (lba, index) as deleted (0xE5). */
static fat_result_t delete_entry_at(uint32_t lba, int idx) {
    if (read_sector(lba) != FAT_OK) return FAT_ERR_IO;
    _sector_buf[idx * 32] = 0xE5;
    return write_sector(lba);
}

/*
 * Find a run of `count` free (0x00 or 0xE5) consecutive directory slots.
 * Returns the LBA and slot index of the first free slot, or FAT_ERR_NOSPC.
 * A run never spans a cluster boundary; cluster-based directories extend to
 * a fresh cluster when the existing chain has no room.
 */
static fat_result_t find_free_run(uint32_t dir_cluster, bool is_root16, int count,
                                  uint32_t *out_lba, int *out_index) {
    if (is_root16) {
        uint32_t max_sectors = (_root_entries * 32 + 511) / 512;
        int run = 0;
        for (uint32_t s = 0; s < max_sectors; s++) {
            if (read_sector(_root_lba + s) != FAT_OK) return FAT_ERR_IO;
            for (int i = 0; i < 16; i++) {
                uint8_t first = _sector_buf[i * 32];
                if (first == 0x00 || first == 0xE5) {
                    if (run == 0) {
                        *out_lba = _root_lba + s;
                        *out_index = i;
                    }
                    if (++run >= count) return FAT_OK;
                } else {
                    run = 0;
                }
            }
        }
        return FAT_ERR_NOSPC;
    }

    uint32_t cur = dir_cluster;
    uint32_t prev = 0;
    while (cur >= 2 && !is_eoc(cur)) {
        uint32_t lba = cluster_lba(cur);
        int run = 0;
        int run_start_sector = -1;
        int run_start_index = -1;
        for (uint32_t s = 0; s < _spc; s++) {
            if (read_sector(lba + s) != FAT_OK) return FAT_ERR_IO;
            for (int i = 0; i < 16; i++) {
                uint8_t first = _sector_buf[i * 32];
                if (first == 0x00 || first == 0xE5) {
                    if (run == 0) {
                        run_start_sector = (int)s;
                        run_start_index = i;
                    }
                    if (++run >= count) {
                        *out_lba = lba + (uint32_t)run_start_sector;
                        *out_index = run_start_index;
                        return FAT_OK;
                    }
                } else {
                    run = 0;
                }
            }
        }
        prev = cur;
        cur = fat_entry(cur);
    }

    /* No existing cluster has a long enough run — allocate a fresh one. */
    if (count > (int)_spc * 16) return FAT_ERR_NOSPC;
    uint32_t new_cluster = alloc_cluster();
    if (new_cluster == 0) return FAT_ERR_NOSPC;
    if (prev) {
        fat_result_t r = write_fat_entry(prev, new_cluster);
        if (r != FAT_OK) return r;
    }
    uint32_t lba = cluster_lba(new_cluster);
    for (uint32_t s = 0; s < _spc; s++) {
        memset(_sector_buf, 0, 512);
        if (write_sector(lba + s) != FAT_OK) return FAT_ERR_IO;
    }
    *out_lba = lba;
    *out_index = 0;
    return FAT_OK;
}

/* Context for remove_dirent's directory walk. */
typedef struct {
    const uint8_t *name8;
    const uint8_t *ext3;
    uint32_t pending_lba[LFN_MAX_SLOTS];
    int pending_idx[LFN_MAX_SLOTS];
    int pending;
    bool found;
    fat_result_t error;
} remove_ctx_t;

/* Process one directory entry. Returns false when scanning should stop. */
static bool remove_entry_at(remove_ctx_t *rc, uint32_t lba, int idx) {
    uint8_t first = _sector_buf[idx * 32];
    if (first == 0x00) return false; /* end of directory */
    if (first == 0xE5) {
        rc->pending = 0;
        return true;
    }
    if (_sector_buf[idx * 32 + 11] == 0x0F) { /* LFN entry */
        if (rc->pending < LFN_MAX_SLOTS) {
            rc->pending_lba[rc->pending] = lba;
            rc->pending_idx[rc->pending] = idx;
        }
        rc->pending++;
        return true;
    }

    dirent_t *de = (dirent_t *)(_sector_buf + idx * 32);
    if (memcmp(de->name, rc->name8, 8) == 0 && memcmp(de->ext, rc->ext3, 3) == 0) {
        uint8_t sfn[11];
        memcpy(sfn, rc->name8, 8);
        memcpy(sfn + 8, rc->ext3, 3);
        uint8_t checksum = lfn_checksum(sfn);

        /* Delete this entry's LFN slots (immediately preceding, checksum
           matching so orphaned LFN slots from other entries are kept). */
        for (int k = rc->pending - 1; k >= 0; k--) {
            uint32_t plba = rc->pending_lba[k];
            int pidx = rc->pending_idx[k];
            if (read_sector(plba) != FAT_OK) {
                rc->error = FAT_ERR_IO;
                return false;
            }
            if (_sector_buf[pidx * 32 + 11] != 0x0F || _sector_buf[pidx * 32 + 13] != checksum)
                break;
            if (delete_entry_at(plba, pidx) != FAT_OK) {
                rc->error = FAT_ERR_IO;
                return false;
            }
        }
        if (delete_entry_at(lba, idx) != FAT_OK) {
            rc->error = FAT_ERR_IO;
            return false;
        }
        rc->found = true;
        return false;
    }
    rc->pending = 0;
    return true;
}

/*
 * Remove a directory entry (and its VFAT LFN slots) by 8.3 short name.
 */
static fat_result_t remove_dirent(uint32_t dir_cluster, bool is_root16, const uint8_t name8[8],
                                  const uint8_t ext3[3]) {
    remove_ctx_t rc;
    memset(&rc, 0, sizeof rc);
    rc.name8 = name8;
    rc.ext3 = ext3;

    if (is_root16) {
        uint32_t max_sectors = (_root_entries * 32 + 511) / 512;
        for (uint32_t s = 0; s < max_sectors; s++) {
            if (read_sector(_root_lba + s) != FAT_OK) return FAT_ERR_IO;
            for (int i = 0; i < 16; i++) {
                if (!remove_entry_at(&rc, _root_lba + s, i)) {
                    if (rc.error != FAT_OK) return rc.error;
                    return rc.found ? FAT_OK : FAT_ERR_NOTFOUND;
                }
            }
        }
        return FAT_ERR_NOTFOUND;
    }

    uint32_t cur = dir_cluster;
    uint32_t steps = 0;
    while (cur >= 2 && !is_eoc(cur)) {
        if (++steps > _cluster_count + 2) return FAT_ERR_IO;
        uint32_t lba = cluster_lba(cur);
        for (uint32_t s = 0; s < _spc; s++) {
            if (read_sector(lba + s) != FAT_OK) return FAT_ERR_IO;
            for (int i = 0; i < 16; i++) {
                if (!remove_entry_at(&rc, lba + s, i)) {
                    if (rc.error != FAT_OK) return rc.error;
                    return rc.found ? FAT_OK : FAT_ERR_NOTFOUND;
                }
            }
        }
        cur = fat_entry(cur);
    }
    return FAT_ERR_NOTFOUND;
}

/*
 * Append a directory entry (plus VFAT LFN slots when `long_name` is given).
 * For FAT16 root the entry is written into the fixed root area; for
 * cluster-based dirs the last cluster is extended if needed.
 */
static fat_result_t append_dirent_ex(uint32_t dir_cluster, bool is_root16, const char *long_name,
                                     const dirent_t *entry) {
    uint8_t slots = (long_name && *long_name) ? lfn_slot_count(long_name) : 0;
    uint32_t lba = 0;
    int idx = 0;
    fat_result_t r = find_free_run(dir_cluster, is_root16, (int)slots + 1, &lba, &idx);
    if (r != FAT_OK) return r;

    if (slots > 0) {
        uint8_t sfn[11];
        memcpy(sfn, entry->name, 8);
        memcpy(sfn + 8, entry->ext, 3);
        uint8_t checksum = lfn_checksum(sfn);

        /* LFN slots are stored in reverse order, immediately before the
           short entry. */
        for (uint8_t k = slots; k >= 1; k--) {
            uint8_t raw[32];
            lfn_encode_slot(raw, long_name, k, slots, checksum);
            int off = (int)(slots - k);
            fat_result_t wr =
                write_entry_at(lba + (uint32_t)((idx + off) / 16), (idx + off) % 16, raw);
            if (wr != FAT_OK) return wr;
        }
    }

    int off = (int)slots;
    return write_entry_at(lba + (uint32_t)((idx + off) / 16), (idx + off) % 16,
                          (const uint8_t *)entry);
}

/* ------------------------------------------------------------------
 * Public write API
 * ------------------------------------------------------------------ */

fat_result_t fat_is_dir(const char *path) {
    if (!_mounted) return FAT_ERR_NOTMOUNTED;
    if (!path || strcmp(path, "/") == 0) return FAT_OK; /* root is a dir */
    dirent_t e;
    fat_result_t r = resolve_path(path, &e);
    if (r != FAT_OK) return r;
    return (e.attr & FAT_ATTR_DIR) ? FAT_OK : FAT_ERR_NOTFILE;
}

fat_result_t fat_mkdir(const char *path) {
    if (!_mounted) return FAT_ERR_NOTMOUNTED;
    if (!path || !*path) return FAT_ERR_NOTFOUND;

    /* Check it doesn't already exist */
    dirent_t existing;
    if (resolve_path(path, &existing) == FAT_OK) return FAT_ERR_EXISTS;

    uint32_t parent_cluster;
    bool parent_root16;
    char component[LFN_MAX_CHARS + 1];
    fat_result_t r = resolve_parent(path, &parent_cluster, &parent_root16, component);
    if (r != FAT_OK) return r;

    /* Allocate one cluster for the new directory */
    uint32_t new_cluster = alloc_cluster();
    if (new_cluster == 0) return FAT_ERR_NOSPC;

    /* Write "." and ".." entries into the new cluster */
    uint32_t new_lba = cluster_lba(new_cluster);
    memset(_sector_buf, 0, 512);

    dirent_t dot;
    memset(&dot, 0, sizeof dot);
    memset(dot.name, ' ', 8);
    memset(dot.ext, ' ', 3);
    dot.name[0] = '.';
    dot.attr = FAT_ATTR_DIR;
    dot.first_cluster_lo = (uint16_t)(new_cluster & 0xFFFF);
    dot.first_cluster_hi = (uint16_t)(new_cluster >> 16);
    memcpy(_sector_buf, &dot, 32);

    dirent_t dotdot;
    memset(&dotdot, 0, sizeof dotdot);
    memset(dotdot.name, ' ', 8);
    memset(dotdot.ext, ' ', 3);
    dotdot.name[0] = '.';
    dotdot.name[1] = '.';
    dotdot.attr = FAT_ATTR_DIR;
    dotdot.first_cluster_lo = (uint16_t)(parent_cluster & 0xFFFF);
    dotdot.first_cluster_hi = (uint16_t)(parent_cluster >> 16);
    memcpy(_sector_buf + 32, &dotdot, 32);

    for (uint32_t s = 0; s < _spc; s++) {
        r = write_sector(new_lba + s);
        if (r != FAT_OK) return r;
        if (s == 0) memset(_sector_buf, 0, 512);
    }

    /* Add entry in parent directory */
    dirent_t entry;
    memset(&entry, 0, sizeof entry);
    bool needs_lfn = false;
    r = make_short_alias(parent_cluster, parent_root16, component, entry.name, entry.ext, NULL,
                         NULL, &needs_lfn);
    if (r != FAT_OK) return r;
    entry.attr = FAT_ATTR_DIR;
    entry.first_cluster_lo = (uint16_t)(new_cluster & 0xFFFF);
    entry.first_cluster_hi = (uint16_t)(new_cluster >> 16);

    return append_dirent_ex(parent_cluster, parent_root16, needs_lfn ? component : NULL, &entry);
}

fat_result_t fat_unlink(const char *path) {
    if (!_mounted) return FAT_ERR_NOTMOUNTED;
    if (!path || !*path) return FAT_ERR_NOTFOUND;

    /* Resolve the entry */
    dirent_t e;
    fat_result_t r = resolve_path(path, &e);
    if (r != FAT_OK) return r;

    /* Refuse to delete a non-empty directory */
    if (e.attr & FAT_ATTR_DIR) {
        uint32_t dcluster = ((uint32_t)e.first_cluster_hi << 16) | e.first_cluster_lo;
        uint32_t cur = dcluster;
        bool non_empty = false;
        while (cur >= 2 && !is_eoc(cur)) {
            uint32_t lba = cluster_lba(cur);
            for (uint32_t s = 0; s < _spc && !non_empty; s++) {
                if (read_sector(lba + s) != FAT_OK) return FAT_ERR_IO;
                for (int i = 0; i < 512 / 32; i++) {
                    const dirent_t *de = (const dirent_t *)(_sector_buf + i * 32);
                    if (de->name[0] == 0x00) goto dir_scan_done;
                    if (de->name[0] == 0xE5) continue;
                    if (de->attr & FAT_ATTR_VOLUME) continue;
                    /* skip . and .. */
                    if (de->name[0] == '.' &&
                        (de->name[1] == ' ' || (de->name[1] == '.' && de->name[2] == ' ')))
                        continue;
                    non_empty = true;
                    break;
                }
            }
            cur = fat_entry(cur);
        }
    dir_scan_done:
        if (non_empty) return FAT_ERR_NOTEMPTY;
    }

    /* Free the cluster chain */
    uint32_t start_cluster = ((uint32_t)e.first_cluster_hi << 16) | e.first_cluster_lo;
    if (start_cluster >= 2) {
        r = free_cluster_chain(start_cluster);
        if (r != FAT_OK) return r;
    }

    /* Find the parent directory, then remove the entry (and any VFAT LFN
       slots) using the short name of the resolved entry. */
    uint32_t parent_cluster;
    bool parent_root16;
    char component[LFN_MAX_CHARS + 1];
    r = resolve_parent(path, &parent_cluster, &parent_root16, component);
    if (r != FAT_OK) return r;

    return remove_dirent(parent_cluster, parent_root16, e.name, e.ext);
}

fat_result_t fat_create(const char *path, const uint8_t *data, uint32_t len) {
    if (!_mounted) return FAT_ERR_NOTMOUNTED;
    if (!path || !*path) return FAT_ERR_NOTFOUND;

    /* Check it doesn't already exist */
    dirent_t existing;
    if (resolve_path(path, &existing) == FAT_OK) return FAT_ERR_EXISTS;

    uint32_t parent_cluster;
    bool parent_root16;
    char component[LFN_MAX_CHARS + 1];
    fat_result_t r = resolve_parent(path, &parent_cluster, &parent_root16, component);
    if (r != FAT_OK) return r;

    /* Allocate clusters for data (at least one even for zero-length) */
    uint32_t first_cluster = 0;
    if (len > 0) {
        first_cluster = alloc_cluster();
        if (first_cluster == 0) return FAT_ERR_NOSPC;

        uint32_t cluster_bytes = (uint32_t)_spc * 512;
        uint32_t cur = first_cluster;
        uint32_t written = 0;

        while (written < len) {
            uint32_t lba = cluster_lba(cur);
            for (uint32_t s = 0; s < _spc && written < len; s++) {
                memset(_sector_buf, 0, 512);
                uint32_t take = len - written;
                if (take > 512) take = 512;
                memcpy(_sector_buf, data + written, take);
                if (write_sector(lba + s) != FAT_OK) {
                    /* Roll back: free allocated clusters on write failure */
                    free_cluster_chain(first_cluster);
                    return FAT_ERR_IO;
                }
                written += take;
            }
            if (written < len) {
                uint32_t next = alloc_cluster();
                if (next == 0) {
                    free_cluster_chain(first_cluster);
                    return FAT_ERR_NOSPC;
                }
                if (write_fat_entry(cur, next) != FAT_OK) {
                    free_cluster_chain(first_cluster);
                    return FAT_ERR_IO;
                }
                cur = next;
            }
            (void)cluster_bytes;
        }
    }

    /* Add directory entry */
    dirent_t entry;
    memset(&entry, 0, sizeof entry);
    bool needs_lfn = false;
    r = make_short_alias(parent_cluster, parent_root16, component, entry.name, entry.ext, NULL,
                         NULL, &needs_lfn);
    if (r != FAT_OK) return r;
    entry.attr = 0x20; /* ARCHIVE */
    entry.first_cluster_lo = (uint16_t)(first_cluster & 0xFFFF);
    entry.first_cluster_hi = (uint16_t)(first_cluster >> 16);
    entry.file_size = len;

    return append_dirent_ex(parent_cluster, parent_root16, needs_lfn ? component : NULL, &entry);
}

/* ------------------------------------------------------------------
 * Rename (same-directory only)
 * ------------------------------------------------------------------ */

fat_result_t fat_rename(const char *old_path, const char *new_path) {
    if (!_mounted) return FAT_ERR_NOTMOUNTED;
    if (!old_path || !*old_path || !new_path || !*new_path) return FAT_ERR_NOTFOUND;

    /* Source must exist */
    dirent_t e;
    fat_result_t r = resolve_path(old_path, &e);
    if (r != FAT_OK) return r;

    /* Destination must not exist */
    dirent_t dup;
    if (resolve_path(new_path, &dup) == FAT_OK) return FAT_ERR_EXISTS;

    /* Both must share the same parent directory */
    uint32_t src_parent, dst_parent;
    bool src_root16, dst_root16;
    char src_comp[LFN_MAX_CHARS + 1], dst_comp[LFN_MAX_CHARS + 1];
    r = resolve_parent(old_path, &src_parent, &src_root16, src_comp);
    if (r != FAT_OK) return r;
    r = resolve_parent(new_path, &dst_parent, &dst_root16, dst_comp);
    if (r != FAT_OK) return r;

    if (src_parent != dst_parent || src_root16 != dst_root16)
        return FAT_ERR_UNSUPPORTED; /* cross-directory moves not supported */

    /* Build the replacement entry: keep the old attributes and data location,
       set the new (possibly aliased) 8.3 name. */
    dirent_t entry = e;
    bool needs_lfn = false;
    r = make_short_alias(dst_parent, dst_root16, dst_comp, entry.name, entry.ext, e.name, e.ext,
                         &needs_lfn);
    if (r != FAT_OK) return r;

    /* Remove the old entry (with any LFN slots) and append the new one. */
    r = remove_dirent(src_parent, src_root16, e.name, e.ext);
    if (r != FAT_OK) return r;

    return append_dirent_ex(dst_parent, dst_root16, needs_lfn ? dst_comp : NULL, &entry);
}

/* ------------------------------------------------------------------
 * Append to existing file (or create if not found)
 * ------------------------------------------------------------------ */

fat_result_t fat_append(const char *path, const uint8_t *data, uint32_t len) {
    if (!_mounted) return FAT_ERR_NOTMOUNTED;
    if (!path || !*path) return FAT_ERR_NOTFOUND;
    if (len == 0) return FAT_OK;

    /* If file doesn't exist, create it */
    dirent_t e;
    fat_result_t r = resolve_path(path, &e);
    if (r == FAT_ERR_NOTFOUND) return fat_create(path, data, len);
    if (r != FAT_OK) return r;
    if (e.attr & FAT_ATTR_DIR) return FAT_ERR_NOTFILE;

    uint32_t old_size = e.file_size;
    uint32_t new_size = old_size + len;
    uint32_t cluster_bytes = (uint32_t)_spc * 512;
    uint32_t start_cluster = ((uint32_t)e.first_cluster_hi << 16) | e.first_cluster_lo;

    /* Find last cluster in chain */
    uint32_t last_cluster;
    if (start_cluster < 2) {
        /* File was zero-length: allocate first cluster */
        last_cluster = alloc_cluster();
        if (last_cluster == 0) return FAT_ERR_NOSPC;
        start_cluster = last_cluster;
    } else {
        /* Walk chain to last cluster. Cache fat_entry() result and bound the
           iteration to the actual cluster count plus a small margin so a
           corrupted (cyclic) FAT is caught quickly instead of hanging. */
        uint32_t cur = start_cluster;
        uint32_t guard = 0;
        const uint32_t guard_max = _cluster_count + 2;
        for (;;) {
            uint32_t next = fat_entry(cur);
            if (is_eoc(next) || next < 2) break;
            cur = next;
            if (++guard > guard_max) return FAT_ERR_IO;
        }
        last_cluster = cur;
    }

    /* Position within last cluster where old data ended */
    uint32_t pos_in_last = old_size % cluster_bytes;
    uint32_t written = 0;

    /* Fill remaining space in last cluster */
    if (pos_in_last > 0) {
        uint32_t sector_in_cluster = pos_in_last / 512;
        uint32_t pos_in_sector = pos_in_last % 512;
        uint32_t lba = cluster_lba(last_cluster) + sector_in_cluster;

        /* Read existing partial sector */
        if (read_sector(lba) != FAT_OK) return FAT_ERR_IO;
        uint32_t avail = 512 - pos_in_sector;
        uint32_t take = (len - written < avail) ? len - written : avail;
        memcpy(_sector_buf + pos_in_sector, data + written, take);
        if (write_sector(lba) != FAT_OK) return FAT_ERR_IO;
        written += take;

        /* Continue with remaining sectors in this cluster */
        sector_in_cluster++;
        while (written < len && sector_in_cluster < _spc) {
            lba = cluster_lba(last_cluster) + sector_in_cluster;
            memset(_sector_buf, 0, 512);
            take = (len - written < 512) ? len - written : 512;
            memcpy(_sector_buf, data + written, take);
            if (write_sector(lba) != FAT_OK) return FAT_ERR_IO;
            written += take;
            sector_in_cluster++;
        }
    }

    /* Allocate new clusters for remaining data */
    while (written < len) {
        uint32_t nc = alloc_cluster();
        if (nc == 0) return FAT_ERR_NOSPC;
        if (write_fat_entry(last_cluster, nc) != FAT_OK) return FAT_ERR_IO;
        last_cluster = nc;

        uint32_t lba = cluster_lba(nc);
        for (uint32_t s = 0; s < _spc && written < len; s++) {
            memset(_sector_buf, 0, 512);
            uint32_t take = (len - written < 512) ? len - written : 512;
            memcpy(_sector_buf, data + written, take);
            if (write_sector(lba + s) != FAT_OK) return FAT_ERR_IO;
            written += take;
        }
    }

    /* Update directory entry file_size and possibly first_cluster */
    uint32_t parent_cluster;
    bool parent_root16;
    char component[LFN_MAX_CHARS + 1];
    r = resolve_parent(path, &parent_cluster, &parent_root16, component);
    if (r != FAT_OK) return r;

    /* Match by the resolved entry's short name (correct when the file has a
       VFAT long name and an auto-generated 8.3 alias). */
    const uint8_t *name8 = e.name;
    const uint8_t *ext3 = e.ext;

    if (parent_root16) {
        uint32_t max_sectors = (_root_entries * 32 + 511) / 512;
        for (uint32_t s = 0; s < max_sectors; s++) {
            if (read_sector(_root_lba + s) != FAT_OK) return FAT_ERR_IO;
            for (int i = 0; i < 512 / 32; i++) {
                dirent_t *de = (dirent_t *)(_sector_buf + i * 32);
                if (de->name[0] == 0x00) return FAT_ERR_NOTFOUND;
                if (de->name[0] == 0xE5) continue;
                if (memcmp(de->name, name8, 8) == 0 && memcmp(de->ext, ext3, 3) == 0) {
                    de->file_size = new_size;
                    de->first_cluster_lo = (uint16_t)(start_cluster & 0xFFFF);
                    de->first_cluster_hi = (uint16_t)(start_cluster >> 16);
                    return write_sector(_root_lba + s);
                }
            }
        }
    } else {
        uint32_t cur = parent_cluster;
        while (cur >= 2 && !is_eoc(cur)) {
            uint32_t lba = cluster_lba(cur);
            for (uint32_t s = 0; s < _spc; s++) {
                if (read_sector(lba + s) != FAT_OK) return FAT_ERR_IO;
                for (int i = 0; i < 512 / 32; i++) {
                    dirent_t *de = (dirent_t *)(_sector_buf + i * 32);
                    if (de->name[0] == 0x00) return FAT_ERR_NOTFOUND;
                    if (de->name[0] == 0xE5) continue;
                    if (memcmp(de->name, name8, 8) == 0 && memcmp(de->ext, ext3, 3) == 0) {
                        de->file_size = new_size;
                        de->first_cluster_lo = (uint16_t)(start_cluster & 0xFFFF);
                        de->first_cluster_hi = (uint16_t)(start_cluster >> 16);
                        return write_sector(lba + s);
                    }
                }
            }
            cur = fat_entry(cur);
        }
    }
    return FAT_ERR_NOTFOUND;
}

/* ------------------------------------------------------------------ */
/* Atomic replace:  write to "/_ATOMIC.TMP" -> unlink target ->        */
/*                  rename tmp over target. Single-threaded firmware   */
/*                  only (one shared tmp slot).                        */
/* ------------------------------------------------------------------ */
fat_result_t fat_write_atomic(const char *path, const uint8_t *data, uint32_t len) {
    if (!_mounted) return FAT_ERR_NOTMOUNTED;
    if (!path || !*path) return FAT_ERR_NOTFOUND;

    /* Keep the temp file in the same directory: fat_rename cannot move
       across directories. */
    char tmp[256];
    const char *slash = strrchr(path, '/');
    size_t dlen = slash ? (size_t)(slash - path) : 0;
    if (dlen == 0) {
        memcpy(tmp, "/_ATOMIC.TMP", 13);
    } else {
        if (dlen + 13 > sizeof tmp) return FAT_ERR_NAMETOOLONG;
        memcpy(tmp, path, dlen);
        memcpy(tmp + dlen, "/_ATOMIC.TMP", 13);
    }

    (void)fat_unlink(tmp); /* clean any stale temp from an interrupted call */

    fat_result_t r = fat_create(tmp, data, len);
    if (r != FAT_OK) return r;

    fat_result_t ur = fat_unlink(path);
    if (ur != FAT_OK && ur != FAT_ERR_NOTFOUND) {
        (void)fat_unlink(tmp);
        return ur;
    }

    r = fat_rename(tmp, path);
    if (r != FAT_OK) (void)fat_unlink(tmp);
    return r;
}
