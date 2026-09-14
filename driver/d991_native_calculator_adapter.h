#ifndef D991_NATIVE_CALCULATOR_ADAPTER_H
#define D991_NATIVE_CALCULATOR_ADAPTER_H
#include "d991_native_api.h"
#include "calculator_engine.h"
typedef struct { calculator_engine_t *engine; } d991_native_calculator_adapter_t;
int32_t d991_native_calculator_eval(void *context, const char *expression,
                                    size_t length, char *result, size_t capacity);
#endif
