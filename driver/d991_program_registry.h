#ifndef D991_PROGRAM_REGISTRY_H
#define D991_PROGRAM_REGISTRY_H

#include "d991_program_package.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    d991_program_package_t *program;
    size_t capacity;
    size_t count;
    size_t rejected;
} d991_program_registry_t;

bool d991_program_registry_init(d991_program_registry_t *registry,
                                d991_program_package_t *storage,
                                size_t capacity);
void d991_program_registry_clear(d991_program_registry_t *registry);
bool d991_program_registry_add(d991_program_registry_t *registry,
                               const d991_program_package_t *package);
void d991_program_registry_sort(d991_program_registry_t *registry);

#ifdef __cplusplus
}
#endif

#endif
