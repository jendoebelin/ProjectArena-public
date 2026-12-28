"""Linear STEX data. R mixes the player's accent paint, G is the energy
channel and B is neutral inlay. UV coordinates are shared by both LODs.
"""
import struct
import numpy as np


def design(path, sex):
    atlas = np.zeros((512,512,4),np.uint8)
    atlas[:,:,3] = 255
    # A separate region for the lens and the lamp strips, with a generous
    # blank gutter around the unpainted ceramic and the two main charts.
    atlas[444:506,24:88,1] = 235
    for back in (False,True):
        x0 = 268 if back else 12
        width = (104 if sex=='f' else 146) if back else (110 if sex=='f' else 145)
        y,x = np.mgrid[0:290,0:256].astype(float)
        x = abs(((x-11.5)/232-.5)*2)
        y = (y-11.5)/266*(310 if back else 245)+25
        m = np.zeros((*x.shape,3))
        # Half width parameter is normalised so the diagonals keep the
        # same visual rhythm on both widths. Coverage is linear at the cuts.
        def ink(s,r=0,g=0,b=0):
            t = np.clip(s+.5,0,1)[...,None]
            m[:] = m*(1-t) + np.asarray([r,g,b])*t
        def band(z,span,lo=0,hi=2):
            return np.minimum(span*.5-abs(z),np.minimum(x-lo,hi-x)*width)
        def cut(y0,y1):
            return np.minimum(y-y0,y1-y)
        if not back:
            # The officer's chevron starts under the crest. Broad, quiet
            # enamel on the upper inset framed by a thin satin return.
            main = 168 - 66*np.maximum(x-.065,0)
            d = y-main
            ink(d*-1-20,.12)
            ink(band(d,36),.89)
            ink(band(d+18,2.2),0,0,.62)
            ink(band(d+9,3.5,.06,.82),.18)
            ink(band(d-10,4,.06,.73),.18)
            ink(band(d,5.2,.085,.81),.10,.88)
            ink(band(d,5.2,.85,.91),0,0,.92)
            ink(band(d-24,2),.70)
            # The side returns are a different colour, inset below the chevron.
            side = (x-(.8-.0026*(y-175)))*width
            ink(np.minimum(d-28,side),.86)
            ink(np.minimum(d-28,1.1-abs(side+4.5)),.90)
            for j in range(3):
                ink(band(y-179-j*9+(x-.86)*30,3.9,.808-j*.019,.905-j*.019),0,0,.73)
            bottom = 246 - 23*x**1.5
            ink(y-bottom,.94)
            ink(band(y-bottom+6,2.1),.65)
            ink(np.minimum(cut(189,230),(.082-x)*width),.30)
            ink(np.minimum(cut(199,225),(.031-x)*width),.86)
        else:
            # Spine assembly surrounded by an enamel yoke and ventilation
            # slots. Keep a clean upper back for the native jersey print.
            wing = 203-77*x
            ink(wing-y,.10)
            ink(band(y-wing,29,.19),.93)
            ink(band(y-wing-18,1.8,.22),.80)
            ink(band(y-wing+8,2.7,.25,.94),0,0,.85)
            ink(band(y-wing-4,5.8,.3,.81),.16,.69)
            ink(np.minimum(x*width-23,band(y-wing-49,43)),.22)
            for j in range(3):
                ink(band(y-wing-34-j*12,6.5,.33,.75-.07*j),.97)
                ink(band(y-wing-38-j*12,1.5,.33,.75-.07*j),0,0,.81)
            border = np.interp(y,[40,82,160,226,267,298],[.3,.27,.19,.19,.145,.035])
            ink((border-x)*width,.97)
            ink(band((x-border)*width,2.7),0,0,.65)
            ink((border-.048-x)*width,.79)
            ink(np.minimum(cut(68,264),(.047-x)*width),.26,.60)
            ink(band(y-289+29*x,6),.93)
        atlas[:290, x0-12:x0+244,:3] = np.rint(m*255).astype(np.uint8)
    # Parallel sliding waist plates, registered to their own tapered UVs.
    y,x = np.mgrid[435:507,109:289].astype(float)
    x = abs((x-198.5)/78)
    y = (y-445.5)/48
    a = np.zeros_like(x)
    def mark(d,level):
        t = np.clip(d+.5,0,1)
        a[:] = a*(1-t)+level*t
    side = (x-.59-y*.12)*78
    mark(side,.86)
    mark(1.2-abs(side+4.3),.71)
    mark((y-.84)*48,.53)
    mark((.135-x)*78,.22)
    mark(np.minimum((.04-x)*78,(.19-abs(y-.42))*48),.93)
    mark(np.minimum((.082-abs(y-.42))*48,(.09-abs(x-.82))*78),.26)
    atlas[435:507,109:289,0] = np.rint(a*255).astype(np.uint8)
    import arms
    arms.decorate(atlas)
    path.write_bytes(struct.pack('<4sIII',b'STEX',512,512,0)+atlas.tobytes())
