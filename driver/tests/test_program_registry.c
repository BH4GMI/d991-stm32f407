/* Registry behaviour suite: locks the Rust port of d991_program_registry.c
 * to the C baseline (dedup, VID0 multi-entry, video eviction on full,
 * insertion sort order). */
#include "d991_program_registry.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define D991_TEST_REGISTRY_VIDEO_ID 0x56494430u /* VID0 */

static d991_program_package_t make_package(uint32_t id, const char *name)
{
    d991_program_package_t package;
    memset(&package, 0, sizeof(package));
    package.program_id = id;
    strcpy(package.display_name, name);
    return package;
}

static void test_init_and_clear(void)
{
    d991_program_registry_t registry;
    d991_program_package_t storage[4];
    d991_program_package_t package;

    memset(storage, 0xAA, sizeof(storage));
    assert(!d991_program_registry_init(NULL, storage, 4u));
    assert(!d991_program_registry_init(&registry, NULL, 4u));
    assert(!d991_program_registry_init(&registry, storage, 0u));
    assert(d991_program_registry_init(&registry, storage, 4u));
    assert(registry.program == storage && registry.capacity == 4u);
    assert(registry.count == 0u && registry.rejected == 0u);
    for (size_t index = 0u; index < 4u; ++index) {
        assert(storage[index].program_id == 0u);
        assert(storage[index].display_name[0] == '\0');
    }

    package = make_package(0x1001u, "工具");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(0x1002u, "Alpha");
    assert(d991_program_registry_add(&registry, &package));
    d991_program_registry_clear(&registry);
    assert(registry.count == 0u && registry.rejected == 0u);
    assert(storage[0].program_id == 0u && storage[1].program_id == 0u);

    d991_program_registry_clear(NULL); /* 必须容忍 NULL。 */
}

static void test_dedup_and_invalid(void)
{
    d991_program_registry_t registry;
    d991_program_package_t storage[4];
    d991_program_package_t package;

    assert(d991_program_registry_init(&registry, storage, 4u));
    package = make_package(1u, "a");
    assert(!d991_program_registry_add(NULL, &package));
    assert(!d991_program_registry_add(&registry, NULL));
    package = make_package(0u, "x");
    assert(!d991_program_registry_add(&registry, &package));

    package = make_package(0x1001u, "工具");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(0x1001u, "同名");
    assert(!d991_program_registry_add(&registry, &package));
    assert(registry.count == 1u && registry.rejected == 1u);

    /* VID0 视频包共享同一 program_id,允许多份。 */
    package = make_package(D991_TEST_REGISTRY_VIDEO_ID, "视频A");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(D991_TEST_REGISTRY_VIDEO_ID, "视频B");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(D991_TEST_REGISTRY_VIDEO_ID, "视频C");
    assert(d991_program_registry_add(&registry, &package));
    assert(registry.count == 4u && registry.rejected == 1u);
}

static void test_full_eviction(void)
{
    d991_program_registry_t registry;
    d991_program_package_t storage[3];
    d991_program_package_t package;

    /* 无视频可驱逐时,满注册表拒绝非视频包。 */
    assert(d991_program_registry_init(&registry, storage, 3u));
    package = make_package(0x1001u, "A");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(0x1002u, "B");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(0x1003u, "C");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(0x1004u, "D");
    assert(!d991_program_registry_add(&registry, &package));
    assert(registry.count == 3u && registry.rejected == 1u);
    package = make_package(D991_TEST_REGISTRY_VIDEO_ID, "V");
    assert(!d991_program_registry_add(&registry, &package));
    assert(registry.rejected == 2u);

    /* 满时非视频包从尾部驱逐视频条目;视频包不挤扩展。 */
    assert(d991_program_registry_init(&registry, storage, 3u));
    package = make_package(D991_TEST_REGISTRY_VIDEO_ID, "视频A");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(0x1001u, "Alpha");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(D991_TEST_REGISTRY_VIDEO_ID, "视频B");
    assert(d991_program_registry_add(&registry, &package));

    /* 视频包在满注册表中必须被拒,不能驱逐扩展。 */
    package = make_package(D991_TEST_REGISTRY_VIDEO_ID, "视频C");
    assert(!d991_program_registry_add(&registry, &package));
    assert(registry.count == 3u);

    package = make_package(0x1002u, "Beta");
    assert(d991_program_registry_add(&registry, &package));
    assert(registry.count == 3u && registry.rejected == 1u);
    /* 驱逐的是尾部视频(视频B),扩展 Alpha 与更早的视频A 保留。 */
    assert(strcmp(storage[0].display_name, "视频A") == 0);
    assert(strcmp(storage[1].display_name, "Alpha") == 0);
    assert(strcmp(storage[2].display_name, "Beta") == 0);
    assert(storage[2].program_id == 0x1002u);

    /* 再次满时,非视频包驱逐更早的视频(视频A)。 */
    package = make_package(0x1003u, "Gamma");
    assert(d991_program_registry_add(&registry, &package));
    assert(registry.count == 3u && registry.rejected == 1u);
    assert(strcmp(storage[0].display_name, "Gamma") == 0);
    assert(strcmp(storage[1].display_name, "Alpha") == 0);
    assert(strcmp(storage[2].display_name, "Beta") == 0);

    /* 只剩扩展后,再添加一律拒绝。 */
    package = make_package(0x1004u, "Delta");
    assert(!d991_program_registry_add(&registry, &package));
    assert(registry.count == 3u && registry.rejected == 2u);
}

static void test_sort(void)
{
    d991_program_registry_t registry;
    d991_program_package_t storage[4];
    d991_program_package_t package;

    assert(d991_program_registry_init(&registry, storage, 4u));
    package = make_package(0x1001u, "工具");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(0x1002u, "Alpha");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(0x1003u, "Zeta");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(0x1004u, "Beta");
    assert(d991_program_registry_add(&registry, &package));
    d991_program_registry_sort(&registry);
    assert(strcmp(registry.program[0].display_name, "Alpha") == 0);
    assert(strcmp(registry.program[1].display_name, "Beta") == 0);
    assert(strcmp(registry.program[2].display_name, "Zeta") == 0);
    assert(strcmp(registry.program[3].display_name, "工具") == 0);

    /* 同名按 program_id 升序。 */
    assert(d991_program_registry_init(&registry, storage, 4u));
    package = make_package(0x1009u, "Same");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(0x1002u, "Same");
    assert(d991_program_registry_add(&registry, &package));
    package = make_package(0x1005u, "Same");
    assert(d991_program_registry_add(&registry, &package));
    d991_program_registry_sort(&registry);
    assert(registry.program[0].program_id == 0x1002u);
    assert(registry.program[1].program_id == 0x1005u);
    assert(registry.program[2].program_id == 0x1009u);

    d991_program_registry_sort(NULL); /* 必须容忍 NULL。 */
}

int main(void)
{
    test_init_and_clear();
    test_dedup_and_invalid();
    test_full_eviction();
    test_sort();
    return 0;
}
