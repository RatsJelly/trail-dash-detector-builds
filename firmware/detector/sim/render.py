import sys, glob, os, math
from PIL import Image, ImageDraw, ImageFont
F={1:("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",9,8),
   2:("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",13,16),
   4:("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",21,26),
   6:("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",44,48),
   7:("/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",44,48)}
S=3
fonts={k:ImageFont.truetype(p,s*S) for k,(p,s,h) in F.items()}
def c565(c):
    c=int(c); return (((c>>11)&31)*255//31, ((c>>5)&63)*255//63, (c&31)*255//31)
def render(path):
    try: W,H=[int(v) for v in open("out/_size").read().split()]
    except Exception: W,H=320,240
    if os.path.basename(path).startswith("v4t_"): W,H=240,320   # fw 2.90: the V4 touch kit's Mesh shots (portrait)
    im=Image.new("RGB",(W*S,H*S)); d=ImageDraw.Draw(im)
    for ln in open(path):
        ln=ln.rstrip("\n")
        if ln.startswith("text "):
            head,txt=ln.split("\t",1); _,x,y,f,dt,col=head.split(); x,y,f,dt=int(x),int(y),int(f),int(dt)
            fo=fonts.get(f,fonts[2]); h=F.get(f,F[2])[2]
            if f==1: w=6*len(txt)
            else: w=fo.getlength(txt)/S
            hx=dt%3; vy=dt//3
            x0=x-(0 if hx==0 else w/2 if hx==1 else w); y0=y-(0 if vy==0 else h/2 if vy==1 else h)
            # place glyph baseline: centre text vertically in the font cell
            bb=fo.getbbox("Hg")
            ty=y0*S+(h*S-(bb[3]-bb[1]))/2-bb[1]
            if f==1:
                for i,ch in enumerate(txt): d.text(((x0+i*6)*S,ty),ch,font=fo,fill=c565(col))
            else: d.text((x0*S,ty),txt,font=fo,fill=c565(col))
            continue
        p=ln.split(); op=p[0]; a=[int(v) for v in p[1:]]
        if op=="fillRect": x,y,w,h,c=a; d.rectangle([x*S,y*S,(x+w)*S-1,(y+h)*S-1],fill=c565(c)) if w>0 and h>0 else None
        elif op=="drawRect": x,y,w,h,c=a; d.rectangle([x*S,y*S,(x+w)*S-1,(y+h)*S-1],outline=c565(c),width=S)
        elif op=="line": x0,y0,x1,y1,c=a; d.line([x0*S+S//2,y0*S+S//2,x1*S+S//2,y1*S+S//2],fill=c565(c),width=S)
        elif op=="circle": x,y,r,c=a; d.ellipse([(x-r)*S,(y-r)*S,(x+r+1)*S,(y+r+1)*S],outline=c565(c),width=S)
        elif op=="fcircle": x,y,r,c=a; d.ellipse([(x-r)*S,(y-r)*S,(x+r+1)*S,(y+r+1)*S],fill=c565(c))
        elif op=="frrect": x,y,w,h,r,c=a; d.rounded_rectangle([x*S,y*S,(x+w)*S-1,(y+h)*S-1],radius=r*S,fill=c565(c))
        elif op=="rrect": x,y,w,h,r,c=a; d.rounded_rectangle([x*S,y*S,(x+w)*S-1,(y+h)*S-1],radius=r*S,outline=c565(c),width=S)
        elif op=="tri": d.polygon([(a[0]*S,a[1]*S),(a[2]*S,a[3]*S),(a[4]*S,a[5]*S)],fill=c565(a[6]))
        elif op=="arc":
            x,y,r,ir,s,e,c=a
            # TFT_eSPI: 0 = 6 o'clock, clockwise. PIL: 0 = 3 o'clock, clockwise.
            d.arc([(x-r)*S,(y-r)*S,(x+r)*S,(y+r)*S],s+90,e+90,fill=c565(c),width=(r-ir)*S)
    return im
os.makedirs("png",exist_ok=True)
pre=sys.argv[1] if len(sys.argv)>1 else ""
for p in sorted(glob.glob("out/*.ops")):
    n=os.path.basename(p)[:-4]; render(p).save(f"png/{pre}{n}.png")
print("ok")
