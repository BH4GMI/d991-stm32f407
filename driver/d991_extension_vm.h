#ifndef D991_EXTENSION_VM_H
#define D991_EXTENSION_VM_H

#include "d991_extension_service.h"
#include "d991_program_vm.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool d991_extension_vm_handles(uint8_t call);
d991_program_vm_status_t d991_extension_vm_call(
    d991_extension_service_t *service, d991_program_vm_t *vm, uint8_t call);

#ifdef __cplusplus
}
#endif

#endif
