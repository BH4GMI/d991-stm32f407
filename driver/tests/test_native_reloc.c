/* native 镜像重定位回归:锁定 ABS32 / THM_CALL / THM_JUMP24 的编码、
 * ±16 MiB 范围边界与导入表错误路径。实现已迁入 Rust
 * d991-vm::native_package;本测试仅经由 d991_native_package.h 的 C ABI
 * 驱动,与 golden 字节序一起防止重定位语义漂移。 */
#include "d991_native_package.h"

#include <stdio.h>
#include <string.h>

static uint8_t blob[128]; /* 重定位记录在 [0..12],导入 ID 在 [64..68] */
static uint8_t image[64]; /* 64 字节目标镜像,patch 落在 image+8 */

struct buffer_view {
    const uint8_t *data;
    uint32_t size;
};

static struct buffer_view blob_view;

struct reloc_env {
    uintptr_t target;
};

static bool read_buffer(void *context, uint32_t offset, uint8_t *data,
                        size_t length)
{
    const struct buffer_view *view = (const struct buffer_view *)context;
    if (offset > view->size || length > (size_t)(view->size - offset)) {
        return false;
    }
    memcpy(data, view->data + offset, length);
    return true;
}

static uintptr_t resolve_import(void *context, uint32_t import_id)
{
    const struct reloc_env *env = (const struct reloc_env *)context;
    (void)import_id;
    return env->target;
}

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8u);
}

static void put32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8u);
    p[2] = (uint8_t)(value >> 16u);
    p[3] = (uint8_t)(value >> 24u);
}

static int failures;

static d991_native_package_reader_t make_reader(void)
{
    struct buffer_view *view = &blob_view;
    d991_native_package_reader_t reader;
    view->data = blob;
    view->size = (uint32_t)sizeof(blob);
    reader.context = view;
    reader.size = view->size;
    reader.read = read_buffer;
    return reader;
}

/* 单条重定位子测试:每次把记录写进 blob 后调用一次 apply_relocations。 */
static d991_native_package_status_t run_reloc(uint32_t patch_offset,
                                              uint16_t type,
                                              uint16_t import_index,
                                              uint32_t addend,
                                              uintptr_t target)
{
    struct reloc_env env;
    d991_native_package_t package;
    d991_native_image_t loaded;
    d991_native_package_reader_t reader = make_reader();

    put32(blob + 0u, patch_offset);
    put16(blob + 4u, type);
    put16(blob + 6u, import_index);
    put32(blob + 8u, addend);
    env.target = target;
    memset(&package, 0, sizeof(package));
    package.reloc_offset = 0u;
    package.reloc_count = 1u;
    package.import_offset = 64u;
    package.import_count = 1u;
    memset(image, 0, sizeof(image));
    memset(&loaded, 0, sizeof(loaded));
    loaded.image = image;
    loaded.image_size = (uint32_t)sizeof(image);
    loaded.total_size = (uint32_t)sizeof(image);
    return d991_native_package_apply_relocations(&package, &reader, &loaded,
                                                 resolve_import, &env);
}

static void expect_status(const char *name,
                          d991_native_package_status_t actual,
                          d991_native_package_status_t expected)
{
    if (actual != expected) {
        fprintf(stderr, "native reloc %s: status %s, expected %s\n", name,
                d991_native_package_status_text(actual),
                d991_native_package_status_text(expected));
        ++failures;
    }
}

static void expect_word(const char *name, uint32_t offset, uint32_t expected)
{
    uint8_t bytes[4];
    put32(bytes, expected);
    if (memcmp(image + offset, bytes, 4u) != 0) {
        fprintf(stderr, "native reloc %s: word %02x%02x%02x%02x, expected %08x\n",
                name, image[offset], image[offset + 1u], image[offset + 2u],
                image[offset + 3u], (unsigned)expected);
        ++failures;
    }
}

static void expect_bytes(const char *name, const uint8_t *expected)
{
    if (memcmp(image + 8u, expected, 4u) != 0) {
        fprintf(stderr, "native reloc %s: bytes %02x %02x %02x %02x, "
                        "expected %02x %02x %02x %02x\n", name,
                image[8], image[9], image[10], image[11],
                expected[0], expected[1], expected[2], expected[3]);
        ++failures;
    }
}

int main(void)
{
    static uint8_t golden[4];
    const uintptr_t place = (uintptr_t)image + 8u;

    put32(blob + 64u, 5u); /* 导入 ID 固定为 5,解析器不区分 */

    /* ABS32:target + 正 addend(截断为 32 位)。 */
    expect_status("abs32 positive addend",
                  run_reloc(8u, D991_NATIVE_RELOC_ABS32, 0u, 0x00000100u,
                            0x40001000u),
                  D991_NATIVE_PACKAGE_OK);
    expect_word("abs32 positive addend", 8u, 0x40001100u);

    /* ABS32:负 addend 按 32 位回绕。 */
    expect_status("abs32 negative addend",
                  run_reloc(8u, D991_NATIVE_RELOC_ABS32, 0u, 0xfffffff8u,
                            0x40001000u),
                  D991_NATIVE_PACKAGE_OK);
    expect_word("abs32 negative addend", 8u, 0x40000ff8u);

    /* THM_CALL:±0x1000 golden 编码(F001 F800 / F7FF F800)。 */
    expect_status("thm_call positive",
                  run_reloc(8u, D991_NATIVE_RELOC_THM_CALL, 0u, 0u,
                            place + 0x1000u),
                  D991_NATIVE_PACKAGE_OK);
    put16(golden + 0u, 0xF001u);
    put16(golden + 2u, 0xF800u);
    expect_bytes("thm_call positive", golden);
    expect_status("thm_call negative",
                  run_reloc(8u, D991_NATIVE_RELOC_THM_CALL, 0u, 0u,
                            place - 0x1000u),
                  D991_NATIVE_PACKAGE_OK);
    put16(golden + 0u, 0xF7FFu);
    put16(golden + 2u, 0xF800u);
    expect_bytes("thm_call negative", golden);

    /* THM_JUMP24:±0x1000 golden 编码(F001 B800 / F7FF B800)。 */
    expect_status("thm_jump24 positive",
                  run_reloc(8u, D991_NATIVE_RELOC_THM_JUMP24, 0u, 0u,
                            place + 0x1000u),
                  D991_NATIVE_PACKAGE_OK);
    put16(golden + 0u, 0xF001u);
    put16(golden + 2u, 0xB800u);
    expect_bytes("thm_jump24 positive", golden);
    expect_status("thm_jump24 negative",
                  run_reloc(8u, D991_NATIVE_RELOC_THM_JUMP24, 0u, 0u,
                            place - 0x1000u),
                  D991_NATIVE_PACKAGE_OK);
    put16(golden + 0u, 0xF7FFu);
    put16(golden + 2u, 0xB800u);
    expect_bytes("thm_jump24 negative", golden);

    /* Thumb-2 分支范围边界:|disp| ≤ 16777216 且偶数才接受。 */
    expect_status("thm_call far positive edge",
                  run_reloc(8u, D991_NATIVE_RELOC_THM_CALL, 0u, 0u,
                            place + 16777214u),
                  D991_NATIVE_PACKAGE_OK);
    expect_status("thm_call far positive overflow",
                  run_reloc(8u, D991_NATIVE_RELOC_THM_CALL, 0u, 0u,
                            place + 16777216u),
                  D991_NATIVE_PACKAGE_ERROR_RELOCATIONS);
    expect_status("thm_call far negative edge",
                  run_reloc(8u, D991_NATIVE_RELOC_THM_CALL, 0u, 0u,
                            place - 16777216u),
                  D991_NATIVE_PACKAGE_OK);
    expect_status("thm_call far negative overflow",
                  run_reloc(8u, D991_NATIVE_RELOC_THM_CALL, 0u, 0u,
                            place - 16777218u),
                  D991_NATIVE_PACKAGE_ERROR_RELOCATIONS);
    expect_status("thm_jump24 odd displacement",
                  run_reloc(8u, D991_NATIVE_RELOC_THM_JUMP24, 0u, 0u,
                            place + 0x1001u),
                  D991_NATIVE_PACKAGE_ERROR_RELOCATIONS);

    /* 解析器返回 0:导入失败。 */
    expect_status("resolver null",
                  run_reloc(8u, D991_NATIVE_RELOC_ABS32, 0u, 0u, 0u),
                  D991_NATIVE_PACKAGE_ERROR_IMPORTS);

    /* 导入下标越界:不得发起读取,直接拒绝。 */
    expect_status("import index out of range",
                  run_reloc(8u, D991_NATIVE_RELOC_ABS32, 1u, 0u, 0x40001000u),
                  D991_NATIVE_PACKAGE_ERROR_IMPORTS);

    /* 未知重定位类型。 */
    expect_status("unknown type",
                  run_reloc(8u, 7u, 0u, 0u, 0x40001000u),
                  D991_NATIVE_PACKAGE_ERROR_RELOCATIONS);

    /* patch 偏移边界:== total_size 时剩余不足 4 字节;> total_size 同样
     * 拒绝;恰剩 4 字节(60)可以写入。 */
    expect_status("patch at total_size",
                  run_reloc(64u, D991_NATIVE_RELOC_ABS32, 0u, 0u, 0x40001000u),
                  D991_NATIVE_PACKAGE_ERROR_RELOCATIONS);
    expect_status("patch past total_size",
                  run_reloc(65u, D991_NATIVE_RELOC_THM_CALL, 0u, 0u,
                            0x40001000u),
                  D991_NATIVE_PACKAGE_ERROR_RELOCATIONS);
    expect_status("patch at total_size-4",
                  run_reloc(60u, D991_NATIVE_RELOC_ABS32, 0u, 0u, 0x40001000u),
                  D991_NATIVE_PACKAGE_OK);
    expect_word("patch at total_size-4", 60u, 0x40001000u);

    /* 空参数守卫。 */
    {
        d991_native_package_t package;
        d991_native_image_t loaded_ok;
        d991_native_image_t loaded_null;
        d991_native_package_reader_t null_reader;
        d991_native_package_reader_t reader = make_reader();
        memset(&package, 0, sizeof(package));
        memset(&loaded_ok, 0, sizeof(loaded_ok));
        loaded_ok.image = image;
        loaded_ok.total_size = (uint32_t)sizeof(image);
        memset(&loaded_null, 0, sizeof(loaded_null));
        memset(&null_reader, 0, sizeof(null_reader));
        expect_status("null reader.read",
                      d991_native_package_apply_relocations(
                          &package, &null_reader, &loaded_ok,
                          resolve_import, NULL),
                      D991_NATIVE_PACKAGE_ERROR_ARGUMENT);
        expect_status("null loaded.image",
                      d991_native_package_apply_relocations(
                          &package, &reader, &loaded_null,
                          resolve_import, NULL),
                      D991_NATIVE_PACKAGE_ERROR_ARGUMENT);
        expect_status("null resolver",
                      d991_native_package_apply_relocations(
                          &package, &reader, &loaded_ok, NULL, NULL),
                      D991_NATIVE_PACKAGE_ERROR_ARGUMENT);
    }

    if (failures != 0) {
        printf("native_reloc_tests: %d failure(s)\n", failures);
        return 1;
    }
    printf("native_reloc_tests: OK\n");
    return 0;
}
