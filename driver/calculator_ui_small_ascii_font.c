/* Shared math symbols and LaTeX scripts; ASCII lives in the Latin provider. */
#include "calculator_ui_small_ascii_font.h"
#include "calculator_ui_symbol_font.h"
#include "../assets/fonts/d991_symbols_10px.h"
#include "../assets/fonts/d991_script_4x5.h"

#include <stddef.h>
#include <string.h>

const calculator_ui_small_glyph_t *calculator_ui_symbol_glyph(uint32_t codepoint)
{
    size_t i;
    for(i=0;i<sizeof(d991_symbol_glyphs)/sizeof(d991_symbol_glyphs[0]);++i)
        if(d991_symbol_glyphs[i].codepoint==codepoint)return &d991_symbol_glyphs[i].glyph;
    return NULL;
}

bool calculator_ui_script_read(uint32_t cp, calculator_ui_glyph_t *glyph)
{
    const uint8_t *rows=NULL;
    uint8_t width=4;
    unsigned i;
    if(glyph==NULL)return false;
    if(cp>='0'&&cp<='9')rows=d991_script_digits[cp-'0'];
    else if(cp>='a'&&cp<='z')rows=d991_script_lower[cp-'a'];
    else if(cp>='A'&&cp<='Z')rows=d991_script_upper[cp-'A'];
    else for(i=0;i<sizeof(d991_script_extra)/sizeof(d991_script_extra[0]);++i)
        if(d991_script_extra[i].cp==cp){rows=d991_script_extra[i].rows;width=d991_script_extra[i].width;break;}
    if(rows==NULL)return false;
    glyph->width=width;glyph->height=5;glyph->advance=(uint8_t)(width+1u);
    glyph->x_offset=0;glyph->y_offset=0;
    for(i=0;i<CALCULATOR_UI_GLYPH_MAX_HEIGHT;++i)
        glyph->rows[i]=i<5?(uint16_t)(rows[i]<<(16u-width)):0;
    return true;
}

static bool math_operator(uint32_t cp)
{
    return cp=='+'||cp=='-'||cp=='='||cp=='<'||cp=='>'||cp=='*'||
        cp==0x00b1u||cp==0x00b7u||cp==0x00d7u||cp==0x00f7u||
        (cp>=0x2190u&&cp<=0x21ffu)||cp==0x2213u||
        cp==0x2248u||cp==0x2260u||cp==0x2264u||cp==0x2265u;
}

bool calculator_ui_math_glyph_read(uint32_t cp,bool script,calculator_ui_glyph_t *g)
{
    const calculator_ui_small_glyph_t *src;
    int first=-1,last=-1;
    unsigned row;
    if(g==NULL)return false;
    if(script)return calculator_ui_script_read(cp,g);
    if(cp=='*')cp=0x00d7u;
    if(cp==0x2212u)cp='-';
    src=cp>=32u&&cp<=126u?calculator_ui_small_ascii_glyph(cp):calculator_ui_symbol_glyph(cp);
    if(src==NULL)return false;
    memset(g,0,sizeof(*g));g->width=src->width;g->height=src->height;
    if(cp>='0'&&cp<='9')g->height=8u;
    g->advance=(uint8_t)(g->width+1u);
    for(row=0;row<g->height;++row) {
        g->rows[row]=(uint16_t)(src->rows[row]<<(16u-src->width));
        if(g->rows[row]){if(first<0)first=(int)row;last=(int)row;}
    }
    if(first<0)return true;
    if(math_operator(cp)) {
        g->y_offset=(int8_t)((int)g->height-1-(int)D991_MATH_AXIS-(first+last)/2);
        g->x_offset=1;g->advance=(uint8_t)(g->width+2u);
    } else if(cp=='\'') {
        g->y_offset=2; /* prime stays in the upper half of the body */
    } else {
        g->y_offset=(int8_t)((int)g->height-1-last);
        if(cp==','||cp==';')g->y_offset=(int8_t)(g->y_offset+2);
    }
    return true;
}
