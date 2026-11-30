"""Read the actual C font providers, validate bitmaps/metrics and render a sheet.

Host-only: builds a tiny shared font library; never connects to the calculator.
"""
from pathlib import Path
import ctypes as C
import json
import re
import subprocess
from PIL import Image, ImageDraw, ImageFont

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'tmp/math_font_audit'

class Glyph(C.Structure):
    _fields_=[('rows',C.c_uint16*16),('width',C.c_uint8),('height',C.c_uint8),
              ('advance',C.c_uint8),('x_offset',C.c_int8),('y_offset',C.c_int8)]

def main():
    OUT.mkdir(parents=True,exist_ok=True)
    libpath=OUT/'fonts.dll'
    subprocess.run(['C:/Program Files/mingw64/bin/cc.exe','-shared','-O1','-I',str(ROOT/'driver'),
        '-o',str(libpath),str(ROOT/'driver/calculator_ui_small_ascii_font.c'),
        str(ROOT/'driver/calculator_ui_latin_font.c')],check=True)
    lib=C.CDLL(str(libpath));read=lib.calculator_ui_math_glyph_read
    read.argtypes=[C.c_uint32,C.c_bool,C.POINTER(Glyph)];read.restype=C.c_bool
    def codepoints(asset):
        source=(ROOT/asset).read_text(encoding='utf-8')
        return ''.join(chr(int(cp,16)) for cp in
            re.findall(r'\{0x([0-9a-fA-F]+),(?:\{|[0-9]+,\{)',source))
    groups=[('Body ASCII',False,''.join(chr(i) for i in range(32,127))),
        ('Math symbols',False,codepoints('assets/fonts/d991_symbols_10px.h')),
        ('Scripts',True,"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ ,.:;+-=()[]<>/*!'"+
            codepoints('assets/fonts/d991_script_4x5.h'))]
    font=ImageFont.truetype('C:/Windows/Fonts/consola.ttf',14)
    sheet=Image.new('RGB',(1000,2200),'white');draw=ImageDraw.Draw(sheet)
    records=[];top=10
    for title,script,text in groups:
        draw.text((10,top),title,font=font,fill='black');top+=26
        for i,ch in enumerate(text):
            g=Glyph();assert read(ord(ch),script,C.byref(g)),f'missing U+{ord(ch):04X}'
            assert 0<g.width<=16 and 0<g.height<=16 and g.advance>=g.width
            assert all(not (r&((1<<(16-g.width))-1)) for r in g.rows),'ink outside declared width'
            ys=[r for r in range(g.height) if g.rows[r]]
            baseline=13;x=10+(i%16)*61;y=top+(i//16)*92
            draw.line((x,y+baseline*3,x+43,y+baseline*3),fill='#e0e0e0')
            axis=baseline-(2 if script else 4)
            draw.line((x,y+axis*3,x+43,y+axis*3),fill='#c0deff')
            for r in range(g.height):
                for c in range(g.width):
                    if g.rows[r]&(0x8000>>c):
                        px=x+(c+g.x_offset)*3;py=y+(baseline-g.height+1+g.y_offset+r)*3
                        draw.rectangle((px,py,px+2,py+2),fill='black')
            draw.text((x,y+49),f'{ord(ch):04X}',font=font,fill='#555555')
            draw.text((x,y+66),f'{g.width}/{g.advance}',font=font,fill='#555555')
            records.append(dict(cp=ord(ch),script=script,width=g.width,advance=g.advance,
                top=(1-g.height+g.y_offset+min(ys)) if ys else 0,
                bottom=(1-g.height+g.y_offset+max(ys)) if ys else 0))
        top+=((len(text)+15)//16)*92+15
    for script in [False,True]:
        for ch in '+-=':
            g=Glyph();assert read(ord(ch),script,C.byref(g))
            ys=[r+1-g.height+g.y_offset for r in range(g.height) if g.rows[r]]
            assert min(ys)+max(ys)==-2*(2 if script else 4),(ch,ys)
    # A script arrow must have a full diagonal head, not a three-row cross.
    right=Glyph();left=Glyph()
    assert read(0x2192,True,C.byref(right)) and read(0x2190,True,C.byref(left))
    assert right.rows[0] and right.rows[4] and left.rows[0] and left.rows[4]
    assert right.width==left.width==5
    for r in range(5):
        raw=right.rows[r]>>(16-right.width)
        assert int(f'{raw:05b}'[::-1],2)==left.rows[r]>>(16-left.width)
    sample=Image.new('RGB',(640,180),'white');sd=ImageDraw.Draw(sample)
    for i,ch in enumerate(['+','−','→','←']):
        g=Glyph();assert read(ord(ch),True,C.byref(g))
        px=12+i*155;sd.text((px,8),f'U+{ord(ch):04X}',font=font,fill='black')
        for r in range(g.height):
            for c in range(g.width):
                if g.rows[r]&(0x8000>>c):
                    sd.point((px+c,35+r),fill='black')
                    sd.rectangle((px+c*10,60+r*10,px+c*10+9,60+r*10+9),fill='black')
        sd.text((px,125),'1x / 10x',font=font,fill='#555555')
    sample.save(OUT/'script_signs.png')
    sheet=sheet.crop((0,0,1000,top));sheet.save(OUT/'font_sheet.png')
    (OUT/'metrics.json').write_text(json.dumps(records,ensure_ascii=False,indent=2),encoding='utf-8')
    print(f'{len(records)} glyphs: widths, advances, ink bounds and operator axes OK')
    print(OUT/'font_sheet.png')

if __name__=='__main__':main()
