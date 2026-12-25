# Makes source/src/app/font.h: Exo 2 (OFL) with only the characters that screens.c uses.
# python fonts.py   (needs freetype-py)
import freetype as ft,re,math,os,json
HERE=os.path.dirname(os.path.abspath(__file__));APP=os.path.join(HERE,'..','source','src','app')
SRC=os.path.join(HERE,'exo-2')
DIG='0123456789'
code=re.sub(r'//.*','',open(os.path.join(APP,'screens.c'),encoding='utf-8').read())
def strings(t):return ''.join(re.findall(r'"((?:[^"\\]|\\.)*)"',re.sub(r'#include.*','',t)))
def marked(m):return set(''.join(strings(l) for l in code.split('\n') if '/*%s*/'%m in l))
every=set(strings(code))|set(DIG+'ABCDEF.:-+ ')
FONTS=[('BIG',44,700,set(DIG)),('VAL',29,700,set(DIG+'.-')),('MID',20,700,set('%')),('HEAD',20,600,marked('H')),
       ('BOLD',15,600,every),('TXT',14,400,every),('SMALL',12,400,marked('S')|set(DIG+'-'))]
faces={}
def render(ch,size,wt):
    for s in('latin','cyrillic'):
        if (s,wt) not in faces:faces[s,wt]=ft.Face(open(os.path.join(SRC,'exo-2-%s-%d-normal.woff'%(s,wt)),'rb'))
        a=faces[s,wt]
        if a.get_char_index(ch):
            a.set_char_size(size*64);a.load_char(ch,ft.FT_LOAD_RENDER|ft.FT_LOAD_TARGET_LIGHT);b=a.glyph.bitmap
            return b.width,b.rows,a.glyph.bitmap_left,a.glyph.bitmap_top,a.glyph.linearHoriAdvance/65536,[min(15,(b.buffer[y*b.pitch+x]*15+127)//255) for y in range(b.rows) for x in range(b.width)]
    raise SystemExit('no glyph %r'%ch)
G=[];bits=bytearray();first=[]
def put(cp,w,h,x,y,adv,px):
    G.append((cp,len(bits),w,h,x,y,round(adv*16)));px=px+[0]*(len(px)&1);bits.extend(px[i]<<4|px[i+1] for i in range(0,len(px),2))
for n,size,wt,cs in FONTS:
    first.append(len(G));z=len(bits);d=max(render(c,size,wt)[4] for c in DIG)
    for ch in sorted(cs):
        w,h,x,y,a,px=render(ch,size,wt)
        if ch in DIG:x+=round((d-a)/2);a=d            # digits of equal width
        put(ord(ch),w,h,x,y,a,px)
    print(n,len(G)-first[-1],'glyphs',len(bits)-z+10*(len(G)-first[-1]),'bytes')
first.append(len(G))
def fan(turn,n=17,k=8):                                # three swept blades and a hub
    def inside(x,y):
        r=math.hypot(x,y)
        return r<1.7 or 2.6<r<8.4 and (math.degrees(math.atan2(y,x))-turn-9*r)%120<30+4.5*r
    c=n*k/2-.5
    return [round(15*sum(inside((x*k+i-c)/k,(y*k+j-c)/k) for i in range(k) for j in range(k))/k/k) for y in range(n) for x in range(n)]
icons={ord(k):v for k,v in json.load(open(os.path.join(HERE,'icons.json'))).items()}   # warning, Wi-Fi
icons.update((ord('1')+i,(17,17,fan(30*i))) for i in range(4))                     # the turning fan
for c,(w,h,px) in sorted(icons.items()):put(c,w,h,0,0,w,px)
first.append(len(G));assert len(bits)<65536
mid=65.5*16
dial=[(round(mid*math.cos(math.radians(140+2.6*p))),round(mid*math.sin(math.radians(140+2.6*p)))) for p in range(101)]
o='/* Made by design/fonts.py. Exo 2 font, SIL Open Font License 1.1. */\n'
o+='static const uint16_t k_first[F_COUNT + 1] = {%s};\n'%', '.join(map(str,first))
o+='static const glyph_t k_glyphs[] = {\n%s\n};\n'%',\n'.join('  '+', '.join('{%d,%d,%d,%d,%d,%d,%d}'%g for g in G[i:i+6]) for i in range(0,len(G),6))
o+='static const uint8_t k_bits[] = {\n%s\n};\n'%',\n'.join('  '+','.join(map(str,bits[i:i+32])) for i in range(0,len(bits),32))
o+='static const int16_t k_dial[101][2] = {\n%s\n};\n'%',\n'.join('  '+', '.join('{%d,%d}'%p for p in dial[i:i+8]) for i in range(0,101,8))
open(os.path.join(APP,'font.h'),'w',encoding='utf-8',newline='\n').write(o)
print('total',len(bits)+10*len(G))