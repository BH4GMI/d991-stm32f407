#include "d991_program_registry.h"

#include <string.h>

/* VID0 video resources share one program ID and must never starve an
 * executable extension of the fixed registry slots. */
#define D991_PROGRAM_REGISTRY_VIDEO_ID 0x56494430u

bool d991_program_registry_init(d991_program_registry_t *registry,
                                d991_program_package_t *storage,
                                size_t capacity)
{
    if (registry == NULL || storage == NULL || capacity == 0u) return false;
    registry->program = storage;
    registry->capacity = capacity;
    registry->count = 0u;
    registry->rejected = 0u;
    memset(storage, 0, sizeof(*storage) * capacity);
    return true;
}

void d991_program_registry_clear(d991_program_registry_t *registry)
{
    if (registry == NULL) return;
    if (registry->program != NULL) {
        memset(registry->program, 0, sizeof(*registry->program) * registry->capacity);
    }
    registry->count = 0u;
    registry->rejected = 0u;
}

bool d991_program_registry_add(d991_program_registry_t *registry,
                               const d991_program_package_t *package)
{
    size_t index;
    if (registry == NULL || registry->program == NULL || package == NULL ||
        package->program_id == 0u) return false;
    for (index = 0u; index < registry->count; ++index) {
        if (registry->program[index].program_id == package->program_id &&
            package->program_id != D991_PROGRAM_REGISTRY_VIDEO_ID) {
            ++registry->rejected;
            return false;
        }
    }
    if (registry->count >= registry->capacity) {
        if (package->program_id == D991_PROGRAM_REGISTRY_VIDEO_ID) {
            ++registry->rejected;
            return false;
        }
        /* A full registry only evicts video entries for a non-video package,
         * so CONTROL and similar extensions stay reachable on cards that hold
         * many videos. */
        for (index = registry->capacity; index > 0u; --index) {
            if (registry->program[index - 1u].program_id ==
                D991_PROGRAM_REGISTRY_VIDEO_ID) {
                registry->program[index - 1u] = *package;
                return true;
            }
        }
        ++registry->rejected;
        return false;
    }
    registry->program[registry->count++] = *package;
    return true;
}

void d991_program_registry_sort(d991_program_registry_t *registry)
{
    size_t index;
    if (registry == NULL) return;
    for (index = 1u; index < registry->count; ++index) {
        d991_program_package_t value = registry->program[index];
        size_t position = index;
        while (position != 0u) {
            d991_program_package_t *previous = &registry->program[position - 1u];
            int order = strcmp(value.display_name, previous->display_name);
            if (order > 0 || (order == 0 && value.program_id >= previous->program_id)) break;
            registry->program[position] = *previous;
            --position;
        }
        registry->program[position] = value;
    }
}
