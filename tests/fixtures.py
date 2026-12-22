"""Builds a stand-in game folder and VRM entirely from scratch (no game or third-party assets).
usage: fixtures.py OUTDIR raw|png [--multi]"""
import sys, os, struct, json, io, math
import numpy as np
OUT, MODE = sys.argv[1], sys.argv[2]
def rx(a): c,s=math.cos(a),math.sin(a); return np.array([[1,0,0],[0,c,-s],[0,s,c]])
def ry(a): c,s=math.cos(a),math.sin(a); return np.array([[c,0,s],[0,1,0],[-s,0,c]])
def rz(a): c,s=math.cos(a),math.sin(a); return np.array([[c,-s,0],[s,c,0],[0,0,1]])
def pad(b,a=16): return b+bytes(-len(b)%a)

# ---------- shared shape: tubes around bones ----------
def tube(a,b,ra,rb,n=12,m=6,cap=True):
    a,b=np.array(a,float),np.array(b,float); d=(b-a)/np.linalg.norm(b-a); u=np.cross(d,[0,0,1] if abs(d[2])<.9 else [0,1,0]); u/=np.linalg.norm(u); v=np.cross(d,u)
    P,N,UV,T=[],[],[],[]
    for i in range(m+1):
        t=i/m; r=(ra*(1-t)+rb*t)*(math.sin(math.pi*min(max(t,.03),.97))**.25 if cap else 1)
        for k in range(n+1):
            q=2*math.pi*k/n; o=math.cos(q)*u+math.sin(q)*v; P.append(a+(b-a)*t+o*r); N.append(o); UV.append((k/n,t))
    for i in range(m):
        for k in range(n):
            p=i*(n+1)+k; T+=[(p,p+1,p+n+2),(p,p+n+2,p+n+1)]
    P,N,T=map(np.array,(P,N,T)); g=np.cross(P[T[:,1]]-P[T[:,0]],P[T[:,2]]-P[T[:,0]]); 
    if (g*N[T[:,0]]).sum()<0: T=T[:,::-1]
    return P,N,np.array(UV),T

# ---------- fake 2B ----------
B=[]  # name,id,parent,local(zero pose),euler
def bone(name,parent,zero,e=(0,0,0)):
    B.append([name,parent,np.array(zero,float),e]); return name
Z={}
def add(name,parent,pos,e=(0,0,0)): Z[name]=np.array(pos,float); B.append([name,parent,Z[name]-(Z[parent] if parent else 0),e])
add('root',None,(0,0,0)); add('hip','root',(0,1.0,0)); add('pelvisB','hip',(0,.98,0))
add('sp1','hip',(0,1.06,.0)); add('sp2','sp1',(0,1.15,.01)); add('sp3','sp2',(0,1.25,.0)); add('neck','sp3',(0,1.44,-.01)); add('head','neck',(0,1.52,.01)); add('face','head',(0,1.55,.05)); add('jaw','face',(0,1.53,.08))
for h,x in enumerate((-.06,-.03,0,.03,.06)): add(f'hair{h}','head',(x,1.62,.07)); add(f'hair{h}b',f'hair{h}',(x*1.3,1.5,.09))
add('weaponBack','sp3',(0,1.3,-.2))
A=.75
for s,S in ((1,'L'),(-1,'R')):
    add('cl'+S,'sp3',(.03*s,1.40,0)); add('ua'+S,'cl'+S,(.15*s,1.40,-.01),(0,.05*s,-A*s)); add('uat'+S,'ua'+S,(.27*s,1.40,-.01),(.1,0,0)); add('fa'+S,'ua'+S,(.40*s,1.40,-.01),(0,-.15*s,0)); add('fat'+S,'fa'+S,(.52*s,1.40,-.01)); add('ha'+S,'fa'+S,(.63*s,1.40,-.01),(.3,0,0)); add('wp'+S,'ha'+S,(.70*s,1.36,0))
    for f,(dz,l) in enumerate(((.03,.035),(.027,.04),(.008,.045),(-.012,.04),(-.03,.033))):
        x0=.655 if f==0 else .72; z0=dz+(.01 if f==0 else 0); y0=1.39 if f==0 else 1.40
        step=(l*.7*s,-.003,l*.6) if f==0 else (l*s,0,0); par='ha'+S
        for k in range(3): p=np.array([x0*s,y0,z0-.01])+np.array(step)*k; add(f'f{f}{k}{S}',par,p,(0,0,-.12*s) if f else (0,0,0)); par=f'f{f}{k}{S}'
    add('th'+S,'pelvisB',(.085*s,.93,0),(.02,0,.03*s)); add('kn'+S,'th'+S,(.085*s,.52,.01),(.05,0,0)); add('ft'+S,'kn'+S,(.085*s,.125,-.02),(-.07,0,-.03*s)); add('to'+S,'ft'+S,(.085*s,.03,.09))
for k in range(8):
    q=math.pi*(k+.5)/4
    for j,(r,y) in enumerate(((.12,.95),(.15,.82),(.18,.68))): add(f'sk{k}{"abc"[j]}','hip' if j==0 else f'sk{k}{"abc"[j-1]}',(r*math.sin(q),y,r*math.cos(q)),(.1,.2,0) if j==0 else (0,0,0))
names=[b[0] for b in B]; idx={n:i for i,n in enumerate(names)}; ids=[(i*7+3)%211 for i in range(len(B))]
W=[];R=[];TP=[]
for n,p,l,e in B:
    r=rz(e[2])@ry(e[1])@rx(e[0])
    if p is None: R.append(r);W.append(l);TP.append(l)
    else: q=idx[p]; R.append(R[q]@r); W.append(W[q]+R[q]@l); TP.append(TP[q]+l)
W=np.array(W)
def half(x): return np.asarray(x,np.float16)
def body2b():
    parts={'Body':[], 'Skirt':[], 'Broken_Body':[], 'Hair':[]}
    def seg(m,a,b,ra,rb,w=None): P,N,UV,T=tube(W[idx[a]],W[idx[b]] if isinstance(b,str) else b,ra,rb); parts[m].append((P,N,UV,T,idx[w or a]))
    for m in ('Body','Broken_Body'):
        seg(m,'hip','sp1',.11,.1);seg(m,'pelvisB',W[idx['pelvisB']]-[0,.08,0],.12,.1);seg(m,'sp1','sp2',.1,.1);seg(m,'sp2','sp3',.1,.11);seg(m,'sp3','neck',.12,.05);seg(m,'neck','head',.04,.04)
        seg(m,'head',W[idx['head']]+[0,.155,0],.08,.08); seg(m,'face',W[idx['face']]+[0,0,.03],.03,.02); seg(m,'jaw',W[idx['jaw']]+[0,-.02,.01],.02,.01)
        for S in 'LR':
            seg(m,'cl'+S,'ua'+S,.045,.045);seg(m,'ua'+S,'fa'+S,.04,.035);seg(m,'uat'+S,'fa'+S,.04,.035);seg(m,'fa'+S,'ha'+S,.033,.025);seg(m,'fat'+S,'ha'+S,.03,.025);seg(m,'ha'+S,'f20'+S,.03,.035)
            for f in range(5):
                for k in range(3): seg(m,f'f{f}{k}{S}', f'f{f}{k+1}{S}' if k<2 else W[idx[f'f{f}2{S}']]+(W[idx[f'f{f}2{S}']]-W[idx[f'f{f}1{S}']])*.8,.009,.008)
            seg(m,'th'+S,'kn'+S,.075,.05);seg(m,'kn'+S,'ft'+S,.05,.03);seg(m,'ft'+S,'to'+S,.03,.03);a=W[idx['to'+S]];seg(m,'to'+S,a+[0,-.005,.06],.025,.02);seg(m,'ft'+S,[W[idx['ft'+S]][0],0,W[idx['ft'+S]][2]-.03],.015,.01)
    for k in range(8): seg('Skirt',f'sk{k}a',f'sk{k}b',.04,.045); seg('Skirt',f'sk{k}b',f'sk{k}c',.045,.05); seg('Skirt',f'sk{k}c',W[idx[f'sk{k}c']]+[0,-.05,0],.05,.05)
    for h in range(5): seg('Hair',f'hair{h}',f'hair{h}b',.02,.015); seg('Hair',f'hair{h}b',W[idx[f'hair{h}b']]+[0,-.05,0],.015,.005)
    return parts
def dds(w,h,four): 
    b=bytearray(128); b[:4]=b'DDS '; struct.pack_into('<7I',b,4,124,0x1007,h,w,w*h//(2 if four==b'DXT1' else 1),1,1); struct.pack_into('<II4s',b,76,32,4,four); return bytes(b)+bytes(w*h//(2 if four==b'DXT1' else 1))
def wmb():
    parts=body2b(); b=bytearray(0x90); out={}
    def at(d,a=16):
        while len(b)%a: b.append(0)
        o=len(b); b.extend(d); return o
    def s(t): return at(t.encode()+b'\0',4)
    bd=b''.join(struct.pack('<2h',ids[i],idx[p] if p else -1)+struct.pack('<21f',*l,*e,1,1,1,*W[i],0,0,0,1,1,1,*TP[i]) for i,(n,p,l,e) in enumerate(B)); out[0x28]=(at(bd),len(B)); out[0x30]=(at(bytes(64)),32)
    bonemap=[(i*5+2)%len(B) for i in range(len(B))]; assert len(set(bonemap))==len(B); inv={v:i for i,v in enumerate(bonemap)}
    vgs=[dict(fl=0xb,v=b'',e=b'',i=[],n=0,ex=20),dict(fl=7,v=b'',e=b'',i=[],n=0,ex=12)]; bat=[];sets=[];inf=[];mesh=list(parts); bb={}
    for mi,m in enumerate(mesh):
        g=vgs[1 if m=='Hair' else 0]; P=np.concatenate([p[0] for p in parts[m]]);N=np.concatenate([p[1] for p in parts[m]]);UV=np.concatenate([p[2] for p in parts[m]]); o=0;T=[];bo=[]
        for p in parts[m]: T.append(p[3]+o); o+=len(p[0]); bo+=[p[4]]*len(p[0])
        T=np.concatenate(T)[:,::-1]; bs=sorted(set(bo)); sets.append([inv[x] for x in bs]); sl={x:i for i,x in enumerate(bs)}
        v0=g['n'];i0=len(g['i'])
        for k in range(len(P)):
            g['v']+=struct.pack('<3f4B',*P[k],127,255,127,255)+half(UV[k]).tobytes()+bytes([sl[bo[k]],0,0,0,255,0,0,0]); nn=half([*N[k],0]).tobytes(); u2=half(UV[k]*2).tobytes()
            g['e']+= (u2+b'\xff\xff\xff\xff'+nn+u2) if g['fl']==0xb else u2+nn
        g['n']+=len(P); g['i']+=list(T.flatten()); bat.append((mi,len(bat),v0,i0,len(P),T.size,T.size//3)); inf.append((1 if m=='Hair' else 0,mi,1 if m=='Hair' else 0,-1,mi,-1)); bb[m]=(P.mean(0),(P.max(0)-P.min(0))/2,bs)
    bat=[(inf[i][0],)+x[1:] for i,x in enumerate(bat)]
    vd=b''
    for g in vgs: vd+=struct.pack('<12I',at(g['v']),at(g['e']),0,0,28,g['ex'],0,0,g['n'],g['fl'],at(np.array(g['i'],'<u2').tobytes()),len(g['i']))
    out[0x38]=(at(vd),2); bat2=bat+[(x[0],x[1],*x[2:]) for x in bat]; out[0x40]=(at(b''.join(struct.pack('<Ii5I',*x) for x in bat2)),len(bat2))
    io=at(b''.join(struct.pack('<IIIiIi',*x) for x in inf)); out[0x48]=(at(struct.pack('<IiIII',s('LOD0'),0,0,io,len(inf))+struct.pack('<IiIII',s('LOD1'),1,len(inf),io,len(inf))),2); out[0x50]=(at(struct.pack('<6f2i',0,.9,0,1,1,1,-1,-1)),1)
    out[0x58]=(at(np.array(bonemap,'<u4').tobytes()),len(bonemap)); out[0x60]=(at(b''.join(struct.pack('<II',at(np.array(x,'<u2').tobytes()),len(x)) for x in sets)),len(sets))
    md=b''
    for n,sh,tx in (('body_m','CLT00_XXXXX',(('g_AlbedoMap',0x11),('g_NormalMap',0x12),('g_MaskMap',0x13),('g_EnvMap',0x999))),('hair_m','HAR00_XXXXX',(('g_AlbedoMap',0x11),))):
        to=at(b''.join(struct.pack('<II',s(a),i) for a,i in tx)); va=at(struct.pack('<IfIf',s('g_AlbedoColor_X'),.02,s('g_Glossiness'),.4)); md+=struct.pack('<4H10I',2016,7,5,15,s(n),s(sh),s('Default'),1,to,len(tx),at(struct.pack('<iII',-1,0,0)),1,va,2)
    out[0x68]=(at(md),2); out[0x70]=(at(b''.join(struct.pack('<I6f4I',s(m),*bb[m][0],*bb[m][1],at(struct.pack('<H',1 if m=='Hair' else 0)),1,at(np.array(bb[m][2],'<u2').tobytes()),len(bb[m][2])) for m in mesh)),4)
    out[0x78]=(at(b''.join(struct.pack('<II',i,1 if m=='Hair' else 0) for i,m in enumerate(mesh))),4); at(b'')
    b[:16]=b'WMB3'+struct.pack('<III',0x20160116,0,0xffff0002); struct.pack_into('<6f',b,16,0,.85,0,.7,.85,.4)
    for k,(o,n) in out.items(): struct.pack_into('<II',b,k,o,n)
    return bytes(b)
def pgh(f):
    s=0x8000 if f<0 else 0; f=abs(f)
    if f<1e-9: return s
    m,e=math.frexp(f); return s|((e-1+47)<<9)|(int(m*1024)&511)
def mot():
    # hip bob (type 1, must stay), fixed forearm offset (type 0) and quantised knee offset (type 3), arm swing
    rec=[(ids[idx['hip']],1,1,np.array([1.,.95,1.],'<f4').tobytes(),3),(ids[idx['faL']],0,0,B[idx['faL']][2][0],0),(ids[idx['knL']],1,3,struct.pack('<HH3B',pgh(B[idx['knL']][2][1]),pgh(0.001),0,1,2),3),(ids[idx['uaL']],5,0,-.2,0),(0x7fff,0xff,0,0.,0)]
    b=bytearray(44); struct.pack_into('<4sIHHIII',b,0,b'mot\0',0x20120405,0,3,44,len(rec),0); b[24:36]=b'pl0000_test\0'; p=44+12*len(rec); data=b''
    for i,ax,t,v,n in rec:
        if t==0: b+=struct.pack('<hBbhhf',i,ax,0,0,0,v)
        else: b+=struct.pack('<hBbhhI',i,ax,t,n,0,p+len(data)); data+=v+bytes(-len(v)%4)
    return bytes(b+data)
def bxm(tree):
    """tree = (name, value or None, [children]); breadth-first so siblings are contiguous, big endian"""
    q=[tree];first=[];i=0
    while i<len(q): first.append(len(q)); q+=q[i][2]; i+=1
    st=bytearray();sm={}
    def S(t):
        if t is None: return 0xffff
        if t not in sm: sm[t]=len(st); st.extend(t.encode()+b'\0')
        return sm[t]
    nd=b''.join(struct.pack('>4H',len(x[2]),first[k] if x[2] else 0,0,k) for k,x in enumerate(q)); pr=b''.join(struct.pack('>2H',S(x[0]),S(x[1])) for x in q); return b'XML\0'+struct.pack('>IHHI',0,len(q),len(q),len(st))+nd+pr+bytes(st)
def clp(chains):
    wk=[]; I=lambda n:str(ids[idx[n]]) if n else '4095'
    for c,ch in enumerate(chains):
        for k,n in enumerate(ch): side=chains[(c+1)%len(chains)]; wk.append(('CLOTH_WK',None,[('no',I(n),[]),('noUp',I(ch[k-1] if k else None),[]),('noDown',I(ch[k+1] if k+1<len(ch) else None),[]),('noSide',I(side[k]),[]),('noPoly','4095',[]),('noFix','4095',[]),('rotLimit','0.5',[]),('offset','0 0 0',[])]))
    return bxm(('CLOTH',None,[('CLOTH_HEADER',None,[('m_Num',str(len(wk)),[]),('m_GravityVec','0 -0.02 0',[])]),('CLOTH_WK_LIST',None,wk)]))
def wta():
    f=[dds(64,64,b'DXT1'),dds(64,64,b'DXT5'),dds(64,64,b'DXT1')]; wtp=b'';o=[]
    for x in f: o.append(len(wtp)); wtp=pad(wtp+x,4096)
    h=bytearray(32); h[:12]=b'WTB\0'+struct.pack('<II',1,3); tabs=[struct.pack('<3I',*o),struct.pack('<3I',*map(len,f)),struct.pack('<3I',*[0x22000020]*3),struct.pack('<3I',0x11,0x12,0x13),b''.join(struct.pack('<5I',k,3,0,1,0) for k in (71,77,71))]
    for i,t in enumerate(tabs): h=bytearray(pad(bytes(h),32)); struct.pack_into('<I',h,12+4*i,len(h)); h+=t
    return pad(bytes(h),32),wtp
def dat(files,big):
    n=len(files); nl=max(len(a) for a,_ in files)+1; o=32; oo=o;eo=oo+4*n;no=eo+4*n;so=no+4+nl*n; so+=-so%4; ho=so+4*n; b=bytearray(ho+32); b[:4]=b'DAT\0'; struct.pack_into('<7I',b,4,n,oo,eo,no,so,ho,0); struct.pack_into('<I',b,no,nl); b[ho:ho+4]=b'HASH'
    for i,(a,d) in enumerate(files):
        al=4096 if a.endswith('wtp') else 16
        while len(b)%al: b.append(0)
        struct.pack_into('<I',b,oo+4*i,len(b)); struct.pack_into('<I',b,so+4*i,len(d)); struct.pack_into('4s',b,eo+4*i,a.split('.')[-1].encode()); b[no+4+nl*i:no+4+nl*i+len(a)]=a.encode(); b+=d
    return bytes(pad(bytes(b)))
def crilayla(d):
    """Encoder written from the format description: greedy matches found with a hash of 3 bytes, output reversed."""
    head,body=d[:256],d[256:][::-1]; bits=[]; tab={}; i=0
    def w(v,n): bits.append(format(v,f'0{n}b'))
    while i<len(body):
        k=body[i:i+3]; j=tab.get(k,-1) if len(k)==3 else -1
        if j>=0 and 3<=i-j<=8194:
            n=3
            while i+n<len(body) and n<2000 and body[j+n]==body[i+n]: n+=1
            w(1,1); w(i-j-3,13); r=n-3
            for l in (2,3,5,8):
                v=min(r,(1<<l)-1); w(v,l); r-=v
                if v!=(1<<l)-1: break
            else:
                while True:
                    v=min(r,255); w(v,8); r-=v
                    if v!=255: break
        else: n=1; w(0,1); w(body[i],8)
        for q in range(i,min(i+n,len(body)-2),1 if n<64 else 16): tab[body[q:q+3]]=q
        i+=n
    s=''.join(bits); s+='0'*(-len(s)%32); c=int(s,2).to_bytes(len(s)//8,'big')[::-1]
    return b'CRILAYLA'+struct.pack('<II',len(body),len(c))+c+head
def utf(name,cols,rows,scramble=False):
    st=bytearray(b'<NULL>\0'); sm={}
    def S(t):
        if t not in sm: sm[t]=len(st); st.extend(t.encode()+b'\0')
        return sm[t]
    F={'Q':(6,'>Q'),'I':(4,'>I'),'H':(2,'>H'),'S':(10,'>I')}; S(name); cd=b''
    for n,t in cols: cd+=struct.pack('>BI',0x50|F[t][0],S(n))
    rd=b''.join(struct.pack(F[t][1],S(r[i]) if t=='S' else r[i]) for r in rows for i,(n,t) in enumerate(cols)); ro=24+len(cd); so=ro+len(rd); tot=so+len(st)
    b=b'@UTF'+struct.pack('>IHHIIIHHI',tot+(-tot%8),1,ro,so,tot,S(name),len(cols),len(rd)//len(rows),len(rows))+cd+rd+bytes(st); b=pad(b,8)
    if scramble:
        m=0x655f;o=bytearray()
        for c in b: o.append(c^(m&255)); m=(m*0x4115)&0xffffffff
        b=bytes(o)
    return b
def cpk(path,files,scr):
    CO=0x8000; blob=b'';rows=[]
    for d,n,x in files:
        c=crilayla(x) if len(x)>400 else x; rows.append((d,n,len(c),len(x),len(blob)+CO-0x800,len(rows))); blob=pad(blob+c,2048)
    ch=lambda t,u:t+struct.pack('<IQ',255,len(u))+u
    toc=ch(b'TOC ',utf('CpkTocInfo',[('DirName','S'),('FileName','S'),('FileSize','I'),('ExtractSize','I'),('FileOffset','Q'),('ID','I')],rows,scr)); h=ch(b'CPK ',utf('CpkHeader',[('TocOffset','Q'),('ContentOffset','Q'),('Files','I'),('Align','H')],[(0x800,CO,len(files),2048)],scr)); assert len(toc)<CO-0x800
    open(path,'wb').write(h.ljust(0x800,b'\0')+toc.ljust(CO-0x800,b'\0')+blob)

# ---------- fake VRoid avatar (VRM 0.x layout: faces -Z, shared vertex buffers, spring joints, alpha lashes) ----------
def vrm(path,v1=False,color=(230,120,150)):
    nd=[];H={}
    def N(name,par,pos,human=None): nd.append([name,par,np.array(pos,float)]); 
    J={}
    def n(name,par,pos,h=None):
        J[name]=len(nd); nd.append([name,J.get(par,-1),np.array(pos,float)]); 
        if h: H[h]=J[name]
    n('Root',None,(0,0,0)); n('Hips','Root',(0,.80,0),'hips'); n('Spine','Hips',(0,.86,0),'spine'); n('Chest','Spine',(0,.96,.01),'chest'); n('UChest','Chest',(0,1.06,0),'upperChest'); n('Neck','UChest',(0,1.19,-.01),'neck'); n('Head','Neck',(0,1.27,0),'head')
    n('HairF','Head',(0,1.45,.09)); n('HairB1','Head',(0,1.4,-.11)); n('HairB2','HairB1',(0,1.1,-.13)); n('HairB3','HairB2',(0,.85,-.14))
    EX=[]
    if '--hairy' in sys.argv:
        for k in range(24): q=math.pi*(.25+1.5*k/23)+0; EX.append((f'X{k}a',f'X{k}b',f'X{k}c')); [n(EX[-1][j],EX[-1][j-1] if j else 'Head',(r*math.sin(q),y-.01*(k%5)*j,r*math.cos(q))) for j,(r,y) in enumerate(((.09,1.46),(.13,1.33),(.14,1.2)))]
    for s,S,L in ((1,'L','left'),(-1,'R','right')):
        n('Sh'+S,'UChest',(.02*s,1.16,0),L+'Shoulder'); n('UA'+S,'Sh'+S,(.10*s,1.155,0),L+'UpperArm'); n('LA'+S,'UA'+S,(.31*s,1.155,0),L+'LowerArm'); n('HA'+S,'LA'+S,(.51*s,1.155,0),L+'Hand')
        for f,nm in enumerate(('Thumb','Index','Middle','Ring','Little')):
            p='HA'+S; segs=('Metacarpal','Proximal','Distal') if v1 else ('Proximal','Intermediate','Distal'); segs=segs if f==0 else ('Proximal','Intermediate','Distal')
            for k in range(3): q=(.53*s+.02*k*s,1.145,.02+.018*k) if f==0 else ((.585+.03*k)*s,1.155,.045-.02*f); n(f'F{f}{k}{S}',p,q,L+nm+segs[k]); p=f'F{f}{k}{S}'
        n('UL'+S,'Hips',(.075*s,.76,0),L+'UpperLeg'); n('LL'+S,'UL'+S,(.075*s,.42,0),L+'LowerLeg'); n('FT'+S,'LL'+S,(.075*s,.07,-.02),L+'Foot'); n('TO'+S,'FT'+S,(.075*s,.02,.08),L+'Toes')
    n('Skirt','Hips',(0,.7,.1)); n('Skirt2','Skirt',(0,.5,.12))
    P0=lambda a:nd[J[a]][2]; parts=[]
    def seg(mat,a,b,ra,rb,w=None): 
        P,Nn,UV,T=tube(P0(a) if isinstance(a,str) else a,P0(b) if isinstance(b,str) else b,ra,rb,16,8); parts.append((mat,P,Nn,UV,T,J[w or a]))
    seg(0,'Hips','Spine',.1,.09);seg(0,'Hips',P0('Hips')-[0,.09,0],.11,.1);seg(0,'Spine','Chest',.09,.09);seg(0,'Chest','UChest',.09,.1);seg(0,'UChest','Neck',.1,.04);seg(0,'Neck','Head',.035,.035);seg(1,'Head',P0('Head')+[0,.24,0],.11,.11)
    seg(1,[0,1.34,.1],[0,1.34,.14],.02,.01,'Head')
    for S in 'LR':
        seg(0,'Sh'+S,'UA'+S,.035,.035);seg(0,'UA'+S,'LA'+S,.032,.028);seg(0,'LA'+S,'HA'+S,.027,.02);seg(0,'HA'+S,'F20'+S,.02,.028)
        for f in range(5):
            for k in range(3): seg(0,f'F{f}{k}{S}',f'F{f}{k+1}{S}' if k<2 else P0(f'F{f}2{S}')*2-P0(f'F{f}1{S}'),.008,.007)
        seg(0,'UL'+S,'LL'+S,.065,.045);seg(0,'LL'+S,'FT'+S,.043,.028);x=P0('FT'+S);seg(2,x+[0,-.035,-.03],P0('TO'+S)+[0,.015,0],.035,.035,'FT'+S);seg(2,'TO'+S,P0('TO'+S)+[0,.01,.07],.03,.025)
    seg(3,'HairB1','HairB2',.05,.05);seg(3,'HairB2','HairB3',.05,.04);seg(3,'HairB3',[0,.7,-.14],.04,.01);seg(3,'HairF',[0,1.36,.12],.03,.01)
    for x in EX: seg(3,x[0],x[1],.02,.02);seg(3,x[1],x[2],.02,.015);seg(3,x[2],P0(x[2])-[0,.08,0],.015,.004)
    P,Nn,UV,T=tube([0,.8,0],[0,.45,0],.12,.24,24,8,False); parts.append((4,P,Nn,UV,T,J['Skirt']))
    for s in (1,-1): c=np.array([.04*s,1.40,.118]); q=np.array([[-.03,-.02,0],[.03,-.02,0],[.03,.02,0],[-.03,.02,0]])+c; parts.append((5,q,np.array([[0,0,1.]]*4),np.array([[0,1],[1,1],[1,0],[0,0.]]),np.array([[0,1,2],[0,2,3]]),J['Head']))
    f=1 if v1 else -1; turn=np.array([f,1,f]); P=np.concatenate([p[1] for p in parts])*turn; Nn=np.concatenate([p[2] for p in parts])*turn; UV=np.concatenate([p[3] for p in parts]); joints=np.concatenate([[p[5]]*len(p[1]) for p in parts]); o=0;tri={}
    for p in parts: tri.setdefault(p[0],[]).append(p[4]+o); o+=len(p[1])
    bv=[];bn=b'';ac=[]
    def view(d): nonlocal bn; bn=pad(bn,4); bv.append(dict(buffer=0,byteOffset=len(bn),byteLength=len(d))); bn+=d; return len(bv)-1
    def acc(a,ct,ty): ac.append(dict(bufferView=view(a.tobytes()),componentType=ct,count=len(a),type=ty)); return len(ac)-1
    def img(w,h,fn):
        y,x=np.mgrid[0:h,0:w]; a=np.zeros((h,w,4),np.uint8); a[...]=fn(x/w,y/h)
        if MODE=='raw': return b'RAW0'+struct.pack('<ii',w,h)+a.tobytes()
        from PIL import Image; b=io.BytesIO(); Image.fromarray(a).save(b,'PNG'); return b.getvalue()
    chk=lambda c:lambda x,y:np.stack([np.where((np.floor(x*8)+np.floor(y*8))%2>0,v,v*.8) for v in c]+[np.full_like(x,255)],-1)
    ims=[img(512,512,chk((250,215,195))),img(300,200,chk((255,225,205))),img(64,64,chk((60,60,70))),img(256,256,chk(color)),img(256,256,chk((80,110,200))),img(256,128,lambda x,y:np.stack([x*0+30,x*0+20,x*0+20,np.where(((x-.5)/.45)**2+((y-.5)/.4)**2<1,np.where((x*10)%1<.6,255,0),0)],-1))]
    pa,na,ua=acc(P.astype('<f4'),5126,'VEC3'),acc(Nn.astype('<f4'),5126,'VEC3'),acc(UV.astype('<f4'),5126,'VEC2'); jo=np.zeros((len(P),4),'<u2');jo[:,0]=joints;we=np.zeros((len(P),4),'<f4');we[:,0]=1; ja,wa=acc(jo,5123,'VEC4'),acc(we,5126,'VEC4')
    prim=[dict(attributes=dict(POSITION=pa,NORMAL=na,TEXCOORD_0=ua,JOINTS_0=ja,WEIGHTS_0=wa),indices=acc(np.concatenate(t).astype('<u4').flatten(),5125,'SCALAR'),material=m) for m,t in tri.items()]
    ib=np.array([np.array([[1,0,0,0],[0,1,0,0],[0,0,1,0],[*-(x[2]*turn),1]],'<f4').flatten() for x in nd],'<f4'); ibm=acc(ib,5126,'MAT4')
    nodes=[dict(name=x[0],translation=list((x[2]-(nd[x[1]][2] if x[1]>=0 else 0))*turn)) for x in nd]
    for i,x in enumerate(nd):
        if x[1]>=0: nodes[x[1]].setdefault('children',[]).append(i)
    nodes.append(dict(name='Body',mesh=0,skin=0)); mats=[dict(name=nm,pbrMetallicRoughness=dict(baseColorTexture=dict(index=i),baseColorFactor=[1,1,1,1]),alphaMode=am,doubleSided=ds) for i,(nm,am,ds) in enumerate((('Skin','OPAQUE',False),('Face','MASK',False),('Shoes','OPAQUE',False),('Hair','MASK',True),('Cloth','OPAQUE',True),('EyeLash','BLEND',False)))]
    roots=[J['HairF'],J['HairB1'],J['Skirt']]+[J[x[0]] for x in EX]; ex={'VRMC_springBone':dict(springs=[dict(joints=[dict(node=J[x]) for x in c]) for c in (('HairF',),('HairB1','HairB2','HairB3'),('Skirt','Skirt2'),*EX)]),'VRMC_vrm':dict(specVersion='1.0',meta=dict(name='Tester'),humanoid=dict(humanBones={k:dict(node=v) for k,v in H.items()}))} if v1 else {'VRM':dict(meta=dict(title='テスト'),humanoid=dict(humanBones=[dict(bone=k,node=v) for k,v in H.items()]),secondaryAnimation=dict(boneGroups=[dict(bones=roots)]))}
    j=dict(asset=dict(version='2.0'),extensionsUsed=list(ex),extensions=ex,scene=0,scenes=[dict(nodes=[0,len(nodes)-1])],nodes=nodes,meshes=[dict(primitives=prim)],skins=[dict(joints=list(range(len(nd))),inverseBindMatrices=ibm)],materials=mats,textures=[dict(source=i) for i in range(6)],images=[dict(bufferView=view(x),mimeType='image/png') for x in ims],accessors=ac,bufferViews=bv,buffers=[dict(byteLength=len(bn))])
    js=json.dumps(j,ensure_ascii=False).encode(); js+=b' '*(-len(js)%4); bn=pad(bn,4); open(path,'wb').write(b'glTF'+struct.pack('<II',2,28+len(js)+len(bn))+struct.pack('<II',len(js),0x4E4F534A)+js+struct.pack('<II',len(bn),0x4E4942)+bn)

if __name__=='__main__':
    os.makedirs(OUT+'/data/pl',exist_ok=True); os.makedirs(OUT+'/VRoid',exist_ok=True); w=wmb(); a,p=wta(); D=dat([('pl0000.wta',a),('pl0000_test.mot',mot()),('pl0000_0.clp',clp([[f'sk{k}a',f'sk{k}b',f'sk{k}c'] for k in range(8)])),('pl0000_1.clp',clp([[f'hair{h}',f'hair{h}b'] for h in range(5)])),('pl0000_2.clp',b'garbage'*20)],0); T=dat([('pl0000.wmb',w),('pl0000.wtp',p)],1)
    os.makedirs(OUT+'/expected',exist_ok=True); open(OUT+'/expected/pl0000.dat','wb').write(D); open(OUT+'/expected/pl0000.dtt','wb').write(T); json.dump(dict(names=names,ids=ids),open(OUT+'/expected/bones.json','w'))
    cpk(OUT+'/data/data006.cpk',[('em','em0000.dat',b'x'*50),('pl','pl0000.dat',D),('pl','pl0000.dtt',T)],True); cpk(OUT+'/data/data100.cpk',[('pl','pl000d.dat',D),('pl','pl000d.dtt',T)],False)
    vrm(OUT+'/VRoid/'+('Avatar.vrm'),'--v1' in sys.argv)
    if '--multi' in sys.argv: vrm(OUT+'/VRoid/アバター2.vrm',True,(90,200,120))
