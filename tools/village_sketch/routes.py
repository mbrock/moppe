"""Read the places and ways of a finished world (route-graph.bin)."""
import struct

import numpy as np

KINDS="Harbor Village Crossroads LakeOutlet Trailhead Pass Sanctuary Waterfall Beach Meadow Garden Fountain Campsite Summit ViewBench Waypoint".split()
TIERS="Highway CountryRoad ForestTrack Trail FaintPath".split()
def graph(world):
    b=(world/'route-graph.bin').read_bytes(); o=8
    def r(f):
        nonlocal o
        v=struct.unpack_from('<'+f,b,o); o+=struct.calcsize('<'+f); return v
    assert b[:8]==b'MOPRG001'
    period=r('ff'); n,=r('Q'); P=[]
    for _ in range(n):
        k,s,hf,em,x,z,h,fx,fz,att,reg,fo,ab,node=r('4B9fI')
        P.append(dict(kind=KINDS[k],facing=(fx,fz) if hf else None,at=(x,z),h=h,emergent=em,founded=fo,abandoned=ab,node=node,regard=reg))
    n,=r('Q')
    N=[r('IfffI') for _ in range(n)]
    r('I'); n,=r('Q'); W=[]
    for _ in range(n):
        a,c,t,l=r('IIBB'); r('fff'); L,=r('f'); r('fff'); r('I')
        m,=r('Q'); pts=np.frombuffer(b,'<f4',2*m,o).reshape(-1,2); o+=8*m
        m,=r('Q'); o+=4*m
        W.append(dict(a=a,b=c,tier=TIERS[t],pts=pts,length=L))
    n,=r('Q'); o+=8*n
    assert o==len(b),(o,len(b))
    return period,P,N,W
