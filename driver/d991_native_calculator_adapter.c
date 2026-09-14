#include "d991_native_calculator_adapter.h"
#include <stdio.h>
#include <string.h>
int32_t d991_native_calculator_eval(void *context,const char *expression,size_t length,char *result,size_t capacity)
{
    d991_native_calculator_adapter_t *a=context; char input[256]; calc_complex_t value;
    if(!a||!a->engine||!expression||!result||capacity==0u||length>=sizeof(input))return -1;
    memcpy(input,expression,length);input[length]='\0';
    if(calculator_engine_eval_complex(a->engine,input,&value)!=CALC_OK){result[0]='\0';return -1;}
    if(value.imag==0.0) (void)snprintf(result,capacity,"%.12g",value.real);
    else (void)snprintf(result,capacity,"%.12g%+.12gi",value.real,value.imag);
    result[capacity-1u]='\0'; return (int32_t)strlen(result);
}
