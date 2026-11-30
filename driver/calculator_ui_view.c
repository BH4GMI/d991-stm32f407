#include "calculator_ui_view.h"
#include "d991_ink_layout.h"
#include <stdlib.h>

calculator_ui_rect_t calculator_ui_rect(int16_t x,int16_t y,uint16_t w,uint16_t h)
{ calculator_ui_rect_t r={x,y,w,h};return r; }

bool calculator_ui_rect_contains(calculator_ui_rect_t a,calculator_ui_rect_t b)
{
    return b.x>=a.x && b.y>=a.y && (int32_t)b.x+b.width<=(int32_t)a.x+a.width &&
        (int32_t)b.y+b.height<=(int32_t)a.y+a.height;
}

calculator_ui_rect_t calculator_ui_rect_intersect(calculator_ui_rect_t a,calculator_ui_rect_t b)
{
    int x=a.x>b.x?a.x:b.x,y=a.y>b.y?a.y:b.y;
    int r=(int)a.x+a.width<(int)b.x+b.width?(int)a.x+a.width:(int)b.x+b.width;
    int d=(int)a.y+a.height<(int)b.y+b.height?(int)a.y+a.height:(int)b.y+b.height;
    return calculator_ui_rect((int16_t)x,(int16_t)y,(uint16_t)(r>x?r-x:0),(uint16_t)(d>y?d-y:0));
}

void calculator_ui_flow_init(calculator_ui_flow_t *f,calculator_ui_rect_t r)
{ f->remaining=r; }

bool calculator_ui_flow_take(calculator_ui_flow_t *f,uint16_t h,uint16_t gap,calculator_ui_rect_t *r)
{
    uint16_t consumed;
    if(!f||!r||!h||h>f->remaining.height)return false;
    *r=f->remaining;r->height=h;
    consumed=(uint16_t)(h+(gap<=f->remaining.height-h?gap:f->remaining.height-h));
    f->remaining.y=(int16_t)(f->remaining.y+consumed);
    f->remaining.height=(uint16_t)(f->remaining.height-consumed);
    return true;
}

calculator_ui_rect_t calculator_ui_grid_cell(calculator_ui_rect_t r,
    unsigned rows,unsigned columns,unsigned row,unsigned column)
{
    unsigned x0,x1,y0,y1;
    if(!rows||!columns||row>=rows||column>=columns)return calculator_ui_rect(r.x,r.y,0,0);
    x0=column*r.width/columns;x1=(column+1)*r.width/columns;
    y0=row*r.height/rows;y1=(row+1)*r.height/rows;
    return calculator_ui_rect((int16_t)(r.x+x0),(int16_t)(r.y+y0),(uint16_t)(x1-x0),(uint16_t)(y1-y0));
}

uint16_t calculator_ui_view_text_height(const char *s,const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t mode)
{
    int16_t top,bottom;
    return calculator_ui_text_vertical_bounds(s,font,mode,&top,&bottom)?(uint16_t)(bottom-top+1):0;
}

int16_t calculator_ui_view_text_baseline(calculator_ui_rect_t r,const char *s,
    const calculator_ui_font_provider_t *font,calculator_ui_text_font_t mode)
{
    int16_t top=0,bottom=0;
    (void)calculator_ui_text_vertical_bounds(s,font,mode,&top,&bottom);
    return (int16_t)(r.y+((int)r.height-(bottom-top+1))/2-top);
}

bool calculator_ui_view_text(d991_lcd_t *lcd,calculator_ui_rect_t r,const char *s,
    const calculator_ui_font_provider_t *font,calculator_ui_text_font_t mode,bool black,bool selected)
{
    calculator_ui_text_metrics_t m;
    uint16_t h=calculator_ui_view_text_height(s,font,mode);
    if(!lcd||!s||!r.width||h>r.height ||
       !calculator_ui_text_measure(s,font,mode,false,&m)||m.width>r.width)return false;
    if(selected)d991_lcd_fill_rect(lcd,r.x,r.y,r.width,r.height,true);
    calculator_ui_text_draw_region(lcd,r.x,calculator_ui_view_text_baseline(r,s,font,mode),s,
        font,mode,false,black,r.x,r.y,r.width,r.height);
    return true;
}

static bool view_runs(d991_lcd_t *lcd,calculator_ui_rect_t area,
    const calculator_ui_text_run_t *runs,unsigned count,uint8_t horizontal,bool black,bool labels)
{
    d991_ink_layout_input_t input={0};d991_ink_layout_t layout={0};
    unsigned i;int32_t pen=0;bool ink=false;
    if(!lcd||!runs||count==0)return false;
    input.width=area.width;input.height=area.height;input.horizontal=horizontal;input.vertical=1;
    for(i=0;i<count;++i) {
        calculator_ui_ink_bounds_t b;int32_t l,r,t,d;
        if(labels&&runs[i].baseline_shift)return false;
        if(!calculator_ui_text_ink_bounds(runs[i].text,runs[i].font,runs[i].mode,false,&b))return false;
        l=pen+b.left;r=pen+b.right;t=b.top+runs[i].baseline_shift;d=b.bottom+runs[i].baseline_shift;
        if(labels) {t=b.top-b.bottom;d=0;}
        if(l<INT16_MIN||r>INT16_MAX||t<INT16_MIN||d>INT16_MAX)return false;
        if(b.has_ink) {
            if(!ink||l<input.left)input.left=(int16_t)l;
            if(!ink||r>input.right)input.right=(int16_t)r;
            if(!ink||t<input.top)input.top=(int16_t)t;
            if(!ink||d>input.bottom)input.bottom=(int16_t)d;
            ink=true;
        }
        pen+=b.advance;if(pen>INT16_MAX)return false;
    }
    if(!ink)return true;
    d991_ui_align_ink(&input,&layout);if(!layout.fits)return false;
    pen=0;
    for(i=0;i<count;++i) {
        calculator_ui_text_metrics_t m;
        int16_t baseline=layout.baseline;
        if(labels) {
            calculator_ui_ink_bounds_t b;d991_ink_layout_input_t fragment={0};
            d991_ink_layout_t aligned={0};
            if(!calculator_ui_text_ink_bounds(runs[i].text,runs[i].font,runs[i].mode,false,&b))return false;
            if(b.has_ink) {
                fragment.width=area.width;fragment.height=area.height;
                fragment.left=b.left;fragment.right=b.right;fragment.top=b.top;fragment.bottom=b.bottom;
                fragment.vertical=1;d991_ui_align_ink(&fragment,&aligned);
                if(!aligned.fits)return false;
                baseline=aligned.baseline;
            }
        }
        calculator_ui_text_draw_region(lcd,(int16_t)(area.x+layout.x+pen),
            (int16_t)(area.y+baseline+runs[i].baseline_shift),runs[i].text,runs[i].font,
            runs[i].mode,false,black,area.x,area.y,area.width,area.height);
        (void)calculator_ui_text_measure(runs[i].text,runs[i].font,runs[i].mode,false,&m);
        pen+=m.advance;
    }
    return true;
}

bool calculator_ui_view_runs(d991_lcd_t *lcd,calculator_ui_rect_t area,
    const calculator_ui_text_run_t *runs,unsigned count,uint8_t horizontal,bool black)
{ return view_runs(lcd,area,runs,count,horizontal,black,false); }

bool calculator_ui_view_labels(d991_lcd_t *lcd,calculator_ui_rect_t area,
    const calculator_ui_text_run_t *runs,unsigned count,uint8_t horizontal,bool black)
{ return view_runs(lcd,area,runs,count,horizontal,black,true); }

calculator_ui_surface_t calculator_ui_surface_buffer(uint8_t *pixels,uint16_t w,uint16_t h,uint16_t stride)
{
    calculator_ui_surface_t s={stride>=w?pixels:NULL,w,h,stride,0,{0,0,w,h}};return s;
}

calculator_ui_surface_t calculator_ui_surface_lcd(d991_lcd_t *lcd)
{
    calculator_ui_surface_t s=calculator_ui_surface_buffer(lcd?lcd->framebuffer:NULL,
        D991_LCD_WIDTH,D991_LCD_GRAPHICS_HEIGHT,D991_LCD_WIDTH);
    s.origin_y=1;return s;
}

void calculator_ui_surface_pixel(calculator_ui_surface_t *s,int x,int y,bool black)
{
    size_t at;uint8_t mask;unsigned raw;
    if(!s||!s->pixels||x<0||y<0||x>=s->width||y>=s->height||
       x<s->clip.x||y<s->clip.y||x>=(int)s->clip.x+s->clip.width||
       y>=(int)s->clip.y+s->clip.height)return;
    raw=(unsigned)y+s->origin_y;at=(raw/8)*s->stride+(unsigned)x;mask=(uint8_t)(1u<<(raw%8));
    if(black)s->pixels[at]|=mask;else s->pixels[at]&=(uint8_t)~mask;
}

void calculator_ui_surface_fill(calculator_ui_surface_t *s,calculator_ui_rect_t r,bool black)
{
    int x,y;
    if(!s)return;
    r=calculator_ui_rect_intersect(calculator_ui_rect_intersect(r,s->clip),
        calculator_ui_rect(0,0,s->width,s->height));
    for(y=r.y;y<(int)r.y+r.height;++y)for(x=r.x;x<(int)r.x+r.width;++x)
        calculator_ui_surface_pixel(s,x,y,black);
}

void calculator_ui_surface_line(calculator_ui_surface_t *s,int x,int y,int u,int v,bool black)
{
    int dx=abs(u-x),sx=x<u?1:-1,dy=-abs(v-y),sy=y<v?1:-1,e=dx+dy;
    /* Bounded inputs prevent an off-screen segment monopolising a UI turn. */
    if(dx>4096 || -dy>4096)return;
    for(;;){int e2;calculator_ui_surface_pixel(s,x,y,black);if(x==u&&y==v)break;e2=2*e;
        if(e2>=dy){e+=dy;x+=sx;}if(e2<=dx){e+=dx;y+=sy;}}
}
