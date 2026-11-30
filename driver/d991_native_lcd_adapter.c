#include "d991_native_lcd_adapter.h"
#include "calculator_ui_text_engine.h"
#include <stdio.h>
#include <string.h>
static bool clear(void *ctx, bool black) { d991_native_lcd_adapter_t *a=ctx; if(!a||!a->lcd)return false; d991_lcd_clear_buffer(a->lcd,black); return true; }
static uint32_t adapter_millis(void *ctx) { d991_native_lcd_adapter_t *a=ctx; return a && a->millis ? a->millis(a->context) : 0u; }
static bool input_poll(void *ctx, d991_native_input_event_t *event) { (void)ctx; (void)event; return false; }
static uint64_t input_state(void *ctx) { (void)ctx; return 0u; }
static bool latex(void *ctx,int16_t x,int16_t y,const char*s,size_t n,bool black){d991_native_lcd_adapter_t*a=ctx;return a&&a->text_render&&a->text_render(a->text_context,x,y,s,n,black);}
static bool resource_read(void *ctx,uint32_t off,void*data,size_t len){(void)ctx;(void)off;if(data!=NULL&&len!=0u)memset(data,0,len);return false;}
static bool present(void *ctx,uint16_t x,uint16_t y,uint16_t w,uint16_t h)
{
    d991_native_lcd_adapter_t *a=ctx;
    if(!a || !a->lcd || !w || !h || x>=D991_LCD_WIDTH ||
       y>=D991_LCD_RAM_HEIGHT || (uint32_t)x+w>D991_LCD_WIDTH ||
       (uint32_t)y+h>D991_LCD_RAM_HEIGHT) return false;
    /* Full-canvas requests share the driver's only sent-frame cache. Plot
       slices usually change a narrow curve span and the progress badge. */
    if(x==0 && y==0 && w==D991_LCD_WIDTH && h==D991_LCD_RAM_HEIGHT)
        return d991_lcd_refresh_changed(a->lcd,D991_LCD_REFRESH_COMPATIBLE)==D991_LCD_OK;
    return d991_lcd_refresh_region(a->lcd,x,(uint8_t)y,w,(uint8_t)h,
                                    D991_LCD_REFRESH_COMPATIBLE)==D991_LCD_OK;
}
static bool text(void *ctx,int16_t x,int16_t y,const char*s,size_t n,bool black){d991_native_lcd_adapter_t*a=ctx;return a&&a->text_render&&a->text_render(a->text_context,x,y,s,n,black);}
static void engine_guard_enter(d991_native_lcd_adapter_t *a)
{ if(a&&a->engine_lock_enter)a->engine_lock_enter(a->engine_lock_context); }
static void engine_guard_exit(d991_native_lcd_adapter_t *a)
{ if(a&&a->engine_lock_exit)a->engine_lock_exit(a->engine_lock_context); }
static int32_t calculate(void *ctx,const char*s,size_t n,char*out,size_t cap)
{ d991_native_lcd_adapter_t*a=ctx; calc_complex_t v; char in[256]; if(!a||!a->calculator_engine||!s||!out||cap==0u||n>=sizeof(in))return -1; memcpy(in,s,n);in[n]='\0'; engine_guard_enter(a);
  if(calculator_engine_eval_complex(a->calculator_engine,in,&v)!=CALC_OK){engine_guard_exit(a);out[0]='\0';return -1;}
  engine_guard_exit(a); if(v.imag==0.0)(void)snprintf(out,cap,"%.12g",v.real);else(void)snprintf(out,cap,"%.12g%+.12gi",v.real,v.imag);out[cap-1u]='\0';return (int32_t)strlen(out); }
void d991_native_lcd_adapter_bind(d991_native_lcd_adapter_t *a,d991_lcd_t*l,d991_native_api_t*api,d991_native_canvas_t*c)
{
    if(!a||!l||!api||!c)return;
    memset(a,0,sizeof(*a)); a->lcd=l; memset(api,0,sizeof(*api));
    api->version=D991_NATIVE_API_VERSION; api->size=sizeof(*api); api->millis=adapter_millis;
    api->input_poll=input_poll; api->input_state=input_state; api->canvas_clear=clear;
    api->canvas_present=present; api->canvas_text=text; api->canvas_latex=latex;
    api->resource_read=resource_read; api->calc_eval=calculate; api->context=a;
    memset(c,0,sizeof(*c));c->pixels=l->framebuffer;c->width=D991_LCD_WIDTH;c->height=D991_LCD_RAM_HEIGHT;c->stride=D991_LCD_WIDTH;c->dirty_width=c->width;c->dirty_height=c->height;
}
void d991_native_lcd_adapter_set_calculator_engine(d991_native_lcd_adapter_t *a, calculator_engine_t *e)
{ if(a!=NULL)a->calculator_engine=e; }
void d991_native_lcd_adapter_set_engine_guard(d991_native_lcd_adapter_t *a,
    void (*lock_enter)(void *context), void (*lock_exit)(void *context), void *context)
{ if(a!=NULL){ a->engine_lock_enter=lock_enter; a->engine_lock_exit=lock_exit; a->engine_lock_context=context; } }
uintptr_t d991_native_lcd_adapter_resolve_import(void *context, uint32_t id)
{
    d991_native_lcd_adapter_t *a = context;
    if (a == NULL) return (uintptr_t)0u;
    if (id == D991_NATIVE_IMPORT_MILLIS) return (uintptr_t)a->millis;
    if (id == D991_NATIVE_IMPORT_CANVAS_CLEAR) return (uintptr_t)clear;
    if (id == D991_NATIVE_IMPORT_CANVAS_PRESENT) return (uintptr_t)present;
    if (id == D991_NATIVE_IMPORT_CANVAS_TEXT) return (uintptr_t)text;
    if (id == D991_NATIVE_IMPORT_CALC_EVAL) return (uintptr_t)calculate;
    return (uintptr_t)0u;
}
void d991_native_lcd_adapter_set_text_renderer(d991_native_lcd_adapter_t *a,
    bool (*renderer)(void *, int16_t, int16_t, const char *, size_t, bool), void *context)
{ if (a != NULL) { a->text_render = renderer; a->text_context = context; } }
bool d991_native_lcd_adapter_render_extension_text(void *context,int16_t x,int16_t y,const char *s,size_t n,bool black)
{
    d991_native_text_context_t *t=context; char buffer[256];
    if(!t||!t->lcd||!t->font||!s||n>=sizeof(buffer))return false;
    memcpy(buffer,s,n); buffer[n]='\0'; calculator_ui_text_draw(t->lcd,x,y,buffer,t->font,CALCULATOR_UI_TEXT_FONT_AUTO,true,black,false); return true;
}
