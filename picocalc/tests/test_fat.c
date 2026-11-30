#include "core/filehash.h"
#include "core/lfn.h"
#include "core/sha256.h"
#include "fat.h"
#include "sd.h"
#include "test_util.h"

#include <stdint.h>
#include <string.h>

#define FAKE_SECTOR_COUNT 6000
#define FAT_SIZE_SECTORS 24
#define ROOT_ENTRY_COUNT 512
#define ROOT_DIR_LBA (1 + 2 * FAT_SIZE_SECTORS)

static uint8_t fake_disk[FAKE_SECTOR_COUNT][512];
static sd_result_t fake_init_result = SD_OK;
static int32_t fake_read_error_lba = -1;

sd_result_t sd_init(void) {
    return fake_init_result;
}

sd_result_t sd_read_block(uint32_t lba, uint8_t *buf) {
    if (lba >= FAKE_SECTOR_COUNT || (int32_t)lba == fake_read_error_lba) return SD_ERROR;
    memcpy(buf, fake_disk[lba], 512);
    return SD_OK;
}

sd_result_t sd_write_block(uint32_t lba, const uint8_t *buf) {
    if (lba >= FAKE_SECTOR_COUNT) return SD_ERROR;
    memcpy(fake_disk[lba], buf, 512);
    return SD_OK;
}

static void set_u16(uint8_t *buf, size_t offset, uint16_t value) {
    buf[offset] = (uint8_t)value;
    buf[offset + 1] = (uint8_t)(value >> 8);
}

static void format_fake_fat16(void) {
    memset(fake_disk, 0, sizeof fake_disk);
    uint8_t *boot = fake_disk[0];
    set_u16(boot, 11, 512);
    boot[13] = 1;
    set_u16(boot, 14, 1);
    boot[16] = 2;
    set_u16(boot, 17, ROOT_ENTRY_COUNT);
    set_u16(boot, 19, FAKE_SECTOR_COUNT);
    boot[21] = 0xF8;
    set_u16(boot, 22, FAT_SIZE_SECTORS);
    boot[510] = 0x55;
    boot[511] = 0xAA;
    set_u16(fake_disk[1], 0, 0xFFF8);
    set_u16(fake_disk[1], 2, 0xFFFF);
    set_u16(fake_disk[1 + FAT_SIZE_SECTORS], 0, 0xFFF8);
    set_u16(fake_disk[1 + FAT_SIZE_SECTORS], 2, 0xFFFF);
}

typedef struct {
    int count;
    char name[16];
    uint32_t size;
    bool is_dir;
} list_result_t;

static void capture_entry(const char *name, uint32_t size, bool is_dir, void *ctx) {
    list_result_t *result = ctx;
    result->count++;
    strncpy(result->name, name, sizeof result->name - 1);
    result->name[sizeof result->name - 1] = '\0';
    result->size = size;
    result->is_dir = is_dir;
}

typedef struct {
    int count;
    char short_name[16];
    char long_name[LFN_MAX_CHARS + 1];
    uint32_t size;
    bool is_dir;
} lfn_list_result_t;

static void capture_entry_ex(const char *short_name, const char *long_name, uint32_t size,
                             bool is_dir, void *ctx) {
    lfn_list_result_t *result = ctx;
    result->count++;
    strncpy(result->short_name, short_name, sizeof result->short_name - 1);
    result->short_name[sizeof result->short_name - 1] = '\0';
    if (long_name) {
        strncpy(result->long_name, long_name, sizeof result->long_name - 1);
        result->long_name[sizeof result->long_name - 1] = '\0';
    } else {
        result->long_name[0] = '\0';
    }
    result->size = size;
    result->is_dir = is_dir;
}

void test_fat(void) {
    uint8_t contents[900];
    const uint8_t extra[] = {0xA1, 0xB2, 0xC3, 0xD4};
    uint8_t received[sizeof contents + sizeof extra];
    for (size_t i = 0; i < sizeof contents; i++)
        contents[i] = (uint8_t)(i * 13);

    fat_file_t file;
    CHECK_EQ(fat_open("/MISSING.TXT", &file), FAT_ERR_NOTMOUNTED);

    fake_init_result = SD_NOCARD;
    CHECK_EQ(fat_mount(), FAT_ERR_IO);
    fake_init_result = SD_OK;
    /* MBR partition table must survive the boot sector read. */
    format_fake_fat16();
    memmove(fake_disk[32], fake_disk[0], (FAKE_SECTOR_COUNT - 32) * 512u);
    memset(fake_disk[0], 0, 512);
    fake_disk[0][450] = 0x06;
    fake_disk[0][454] = 32;
    set_u16(fake_disk[0], 458, FAKE_SECTOR_COUNT - 32);
    set_u16(fake_disk[32], 19, FAKE_SECTOR_COUNT - 32);
    fake_disk[0][510] = 0x55;
    fake_disk[0][511] = 0xAA;
    memcpy(fake_disk[32 + ROOT_DIR_LBA], "PART    TXT", 11);
    list_result_t partition_listing = {0};
    CHECK_EQ(fat_mount(), FAT_OK);
    CHECK_EQ(fat_ls("/", capture_entry, &partition_listing), FAT_OK);
    CHECK_EQ(partition_listing.count, 1);
    CHECK_STR_EQ(partition_listing.name, "PART.TXT");

    format_fake_fat16();
    CHECK_EQ(fat_mount(), FAT_OK);
    CHECK_EQ(fat_is_dir("/"), FAT_OK);

    list_result_t listing = {0};
    CHECK_EQ(fat_ls("/", capture_entry, &listing), FAT_OK);
    CHECK_EQ(listing.count, 0);

    CHECK_EQ(fat_create("/HELLO.TXT", contents, sizeof contents), FAT_OK);
    CHECK_EQ(fat_create("/HELLO.TXT", contents, sizeof contents), FAT_ERR_EXISTS);
    CHECK_EQ(fat_open("/HELLO.TXT", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof contents);
    CHECK_EQ(fat_read(&file, received, 512), 512);
    CHECK_EQ(fat_read(&file, received + 512, sizeof contents - 512), sizeof contents - 512);
    CHECK(memcmp(contents, received, sizeof contents) == 0);
    CHECK_EQ(fat_read(&file, received, 1), FAT_ERR_EOF);

    CHECK_EQ(fat_append("/HELLO.TXT", extra, sizeof extra), FAT_OK);
    CHECK_EQ(fat_open("/HELLO.TXT", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof received);
    CHECK_EQ(fat_read(&file, received, sizeof received), sizeof received);
    CHECK(memcmp(contents, received, sizeof contents) == 0);
    CHECK(memcmp(extra, received + sizeof contents, sizeof extra) == 0);

    const uint8_t replacement[] = {'n', 'e', 'w'};
    CHECK_EQ(fat_write_atomic("/HELLO.TXT", replacement, sizeof replacement), FAT_OK);
    CHECK_EQ(fat_open("/HELLO.TXT", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof replacement);
    CHECK_EQ(fat_read(&file, received, sizeof received), sizeof replacement);
    CHECK(memcmp(replacement, received, sizeof replacement) == 0);

    /* A 4-character extension does not fit 8.3, so it must be written as a
       VFAT long name plus an 8.3 alias. This is the on-device .mapp path. */
    uint8_t app[340];
    for (size_t i = 0; i < sizeof app; i++)
        app[i] = (uint8_t)(i * 31 + 7);
    CHECK_EQ(fat_create("/HELLO.MAPP", app, sizeof app), FAT_OK);
    CHECK_EQ(fat_open("/HELLO.MAPP", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof app);
    CHECK_EQ(fat_read(&file, received, sizeof app), sizeof app);
    CHECK(memcmp(app, received, sizeof app) == 0);
    /* The auto-generated 8.3 alias resolves too. */
    CHECK_EQ(fat_open("/HELLO~1.MAP", &file), FAT_OK);

    lfn_list_result_t lex = {0};
    CHECK_EQ(fat_ls_ex("/", capture_entry_ex, &lex), FAT_OK);
    CHECK_EQ(lex.count, 2);
    CHECK_STR_EQ(lex.long_name, "HELLO.MAPP");

    /* Atomic write with binary .mapp content (the original reported bug). */
    uint8_t app2[400];
    for (size_t i = 0; i < sizeof app2; i++)
        app2[i] = (uint8_t)(i * 17 + 3);
    CHECK_EQ(fat_write_atomic("/HELLO.MAPP", app2, sizeof app2), FAT_OK);
    CHECK_EQ(fat_open("/HELLO.MAPP", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof app2);
    CHECK_EQ(fat_read(&file, received, sizeof app2), sizeof app2);
    CHECK(memcmp(app2, received, sizeof app2) == 0);

    /* Append (YMODEM write path) to a long-name file. */
    const uint8_t tail[] = {0xA1, 0xB2, 0xC3, 0xD4};
    CHECK_EQ(fat_append("/HELLO.MAPP", tail, sizeof tail), FAT_OK);
    CHECK_EQ(fat_open("/HELLO.MAPP", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof app2 + sizeof tail);

    /* Rename a long-name file to another long name. */
    CHECK_EQ(fat_rename("/HELLO.MAPP", "/RENAMED.MAPP"), FAT_OK);
    CHECK_EQ(fat_open("/HELLO.MAPP", &file), FAT_ERR_NOTFOUND);
    CHECK_EQ(fat_open("/RENAMED.MAPP", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof app2 + sizeof tail);

    /* A name longer than 12 characters exercises multiple LFN slots. */
    CHECK_EQ(fat_create("/ABI_LAYOUT_PROBE.MAPP", app, sizeof app), FAT_OK);
    CHECK_EQ(fat_open("/ABI_LAYOUT_PROBE.MAPP", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof app);

    /* Unlink must also remove the LFN slots, leaving no orphaned entries. */
    CHECK_EQ(fat_unlink("/RENAMED.MAPP"), FAT_OK);
    CHECK_EQ(fat_unlink("/ABI_LAYOUT_PROBE.MAPP"), FAT_OK);
    listing = (list_result_t){0};
    CHECK_EQ(fat_ls("/", capture_entry, &listing), FAT_OK);
    CHECK_EQ(listing.count, 1); /* only HELLO.TXT remains */
    CHECK_EQ(fat_open("/RENAMED.MAPP", &file), FAT_ERR_NOTFOUND);
    CHECK_EQ(fat_open("/ABI_LAYOUT_PROBE.MAPP", &file), FAT_ERR_NOTFOUND);

    listing = (list_result_t){0};
    CHECK_EQ(fat_ls("/", capture_entry, &listing), FAT_OK);
    CHECK_EQ(listing.count, 1);
    CHECK_STR_EQ(listing.name, "HELLO.TXT");
    CHECK_EQ(listing.size, sizeof replacement);
    CHECK(!listing.is_dir);
    CHECK_EQ(fat_is_dir("/HELLO.TXT"), FAT_ERR_NOTFILE);
    CHECK_EQ(fat_open("/MISSING.TXT", &file), FAT_ERR_NOTFOUND);

    CHECK_EQ(fat_mkdir("/DOCS"), FAT_OK);
    CHECK_EQ(fat_mkdir("/DOCS"), FAT_ERR_EXISTS);
    CHECK_EQ(fat_is_dir("/DOCS"), FAT_OK);
    CHECK_EQ(fat_create("/DOCS/NOTE.TXT", contents, 12), FAT_OK);
    CHECK_EQ(fat_unlink("/DOCS"), FAT_ERR_NOTEMPTY);
    CHECK_EQ(fat_rename("/DOCS/NOTE.TXT", "/DOCS/RENAMED.TXT"), FAT_OK);
    CHECK_EQ(fat_open("/DOCS/RENAMED.TXT", &file), FAT_OK);

    CHECK_EQ(fat_mkdir("/OTHER"), FAT_OK);
    CHECK_EQ(fat_rename("/DOCS/RENAMED.TXT", "/OTHER/RENAMED.TXT"), FAT_ERR_UNSUPPORTED);
    CHECK_EQ(fat_unlink("/DOCS/RENAMED.TXT"), FAT_OK);
    CHECK_EQ(fat_unlink("/DOCS"), FAT_OK);

    /* Hashing a file on the card. "mpkg verify" digests what is installed, so
       end-of-file has to be a normal exit and the byte count must match. */
    uint8_t big[4096];
    for (size_t i = 0; i < sizeof big; i++)
        big[i] = (uint8_t)(i * 7u + 3u);
    CHECK_EQ(fat_create("/BIG.BIN", big, sizeof big), FAT_OK);
    CHECK_EQ(fat_create("/ODD.BIN", big, 1000), FAT_OK);

    uint8_t expected[SHA256_DIGEST_SIZE];
    uint8_t digest[SHA256_DIGEST_SIZE];
    uint32_t hashed = 0;
    sha256_ctx_t ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, big, sizeof big);
    sha256_final(&ctx, expected);

    CHECK_EQ(fat_open("/BIG.BIN", &file), FAT_OK);
    CHECK(filehash_fat_file(&file, digest, &hashed));
    CHECK_EQ(hashed, sizeof big);
    CHECK(memcmp(digest, expected, sizeof digest) == 0);
    /* A file that is an exact multiple of the read chunk must not be
       reported as a failure when the next read hits end-of-file. */
    CHECK_EQ(fat_read(&file, received, 1), FAT_ERR_EOF);

    /* Two digests of the same file agree; a different length does not. */
    sha256_ctx_t short_ctx;
    sha256_init(&short_ctx);
    sha256_update(&short_ctx, big, 1000);
    sha256_final(&short_ctx, expected);
    CHECK_EQ(fat_open("/ODD.BIN", &file), FAT_OK);
    CHECK(filehash_fat_file(&file, digest, &hashed));
    CHECK_EQ(hashed, 1000);
    CHECK(memcmp(digest, expected, sizeof digest) == 0);

    /* The size is optional, and a null file is rejected. */
    CHECK_EQ(fat_open("/BIG.BIN", &file), FAT_OK);
    CHECK(filehash_fat_file(&file, digest, NULL));
    CHECK(!filehash_fat_file(NULL, digest, &hashed));
    CHECK(!filehash_fat_file(&file, NULL, &hashed));

    CHECK_EQ(fat_unlink("/BIG.BIN"), FAT_OK);
    CHECK_EQ(fat_unlink("/ODD.BIN"), FAT_OK);

    fake_read_error_lba = ROOT_DIR_LBA;
    CHECK_EQ(fat_ls("/", capture_entry, &listing), FAT_ERR_IO);
    fake_read_error_lba = -1;
}
