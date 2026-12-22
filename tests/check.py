"""Independently parses the generated files, poses them with 2B-style rotations and checks the result.
usage: check.py GAMEDIR [render.png]"""
import sys,struct,json,math
import numpy as np
G=sys.argv[1]; J=json.load(open(G+'/expected/bones.json')); names,ids=J['names'],J['ids']; ix={n:i for i,n in enumerate(names)}
def dat(p):
    b=open(p,'rb').read(); n,o,_,na,s,h=struct.unpack_from('<6I',b,4); l=struct.unpack_from('<I',b,na)[0]; r={}
    for i in range(n): O,S=struct.unpack_from('<I',b,o+4*i)[0],struct.unpack_from('<I',b,s+4*i)[0]; nm=b[na+4+l*i:na+4+l*i+l].split(b'\0')[0].decode(); r[nm]=b[O:O+S]; assert O%(4096 if nm.endswith('wtp') else 16)==0
    assert b[h:h+4]==b'HASH'; return r
def load(b):
    T=lambda a:struct.unpack_from('<II',b,a); s=lambda o:b[o:b.index(b'\0',o)].decode(); W={}
    o,n=T(0x28); bn=[struct.unpack_from('<2h21f',b,o+88*i) for i in range(n)]; W['bones']=bn
    o,n=T(0x58); bm=struct.unpack_from(f'<{n}I',b,o); assert max(bm)<len(bn)
    o,n=T(0x60); sets=[]
    for i in range(n): a,c=struct.unpack_from('<II',b,o+8*i); sets.append([bm[x] for x in struct.unpack_from(f'<{c}H',b,a)])
    W['maxset']=max(map(len,sets)); o,n=T(0x68); W['mats']=[]
    for i in range(n):
        m=struct.unpack_from('<4H10I',b,o+48*i); W['mats'].append(dict(name=s(m[4]),shader=s(m[5]),tex={s(a):t for a,t in (struct.unpack_from('<II',b,m[8]+8*k) for k in range(m[9]))},var={s(a):t for a,t in (struct.unpack_from('<If',b,m[12]+8*k) for k in range(m[13]))}))
    o,n=T(0x70); W['mesh']=[]
    for i in range(n): m=struct.unpack_from('<I6f4I',b,o+44*i); W['mesh'].append(dict(name=s(m[0]),mats=struct.unpack_from(f'<{m[8]}H',b,m[7]),bones=struct.unpack_from(f'<{m[10]}H',b,m[9])))
    o,n=T(0x78); mm=[struct.unpack_from('<II',b,o+8*i) for i in range(n)]
    go,_=T(0x38); bo,nb=T(0x40); o,n=T(0x48); W['lod']=[]
    for i in range(n):
        nm,lv,st,io,c=struct.unpack_from('<IiIII',b,o+20*i); D=[]; assert st+c<=nb
        for k in range(c):
            g,me,ma,co,pr,un=struct.unpack_from('<IIIiIi',b,io+24*k); g2,bs,v0,i0,nv,ni,np_=struct.unpack_from('<Ii5I',b,bo+28*(st+k)); assert g==g2 and mm[pr]==(me,ma) and ma in W['mesh'][me]['mats'] and np_*3==ni
            q=struct.unpack_from('<12I',b,go+48*g); v=np.frombuffer(b,np.uint8,nv*28,q[0]+28*v0).reshape(nv,28); e=np.frombuffer(b,np.uint8,nv*q[5],q[1]+q[5]*v0).reshape(nv,q[5]); I=np.frombuffer(b,'<u2',ni,q[10]+2*i0).astype(int)
            assert v0+nv<=q[8] and i0+ni<=q[11] and I.max()<q[8]
            wt=v[:,24:].astype(float); assert (wt.sum(1)==255).all(); bi=np.array(sets[bs])[np.where(wt>0,v[:,20:24],0)]
            D.append(dict(mesh=me,mat=ma,P=v[:,:12].copy().view('<f4').astype(float),UV=v[:,16:20].copy().view('<f2').astype(float),B=bi,W=wt/255,I=I.reshape(-1,3),N=e[:,8:16].copy().view('<f2').astype(float)[:,:3] if q[5]==20 else None,ex=e))
        W['lod'].append(D)
    return W
def R(e): 
    c,s=np.cos(e),np.sin(e); X=np.array([[1,0,0],[0,c[0],-s[0]],[0,s[0],c[0]]]);Y=np.array([[c[1],0,s[1]],[0,1,0],[-s[1],0,c[1]]]);Z=np.array([[c[2],-s[2],0],[s[2],c[2],0],[0,0,1]]); return Z@Y@X
def fk(W,rot={},pos={}):
    G=[]
    for i,b in enumerate(W['bones']): l=pos.get(i,np.array(b[2:5])); r=R(np.array(rot.get(i,b[5:8]))); G.append((r,np.array(l)) if b[1]<0 else (G[b[1]][0]@r,G[b[1]][1]+G[b[1]][0]@l))
    return G
def pose(W,D,**k):
    A,Z=fk(W,**k),fk(W); M=np.array([a[0]@z[0].T for a,z in zip(A,Z)]); t=np.array([a[1] for a in A]); z=np.array([x[1] for x in Z]); q=np.einsum('vkij,vkj->vki',M[D['B']],D['P'][:,None]-z[D['B']])+t[D['B']]; return (q*D['W'][...,None]).sum(1)
def main():
    old=load(dat(G+'/expected/pl0000.dtt')['pl0000.wmb']); od=dat(G+'/expected/pl0000.dat')
    for m in ('pl0000','pl000d'):
        a,t=dat(f'{G}/data/pl/{m}.dat'),dat(f'{G}/data/pl/{m}.dtt'); new=load(t['pl0000.wmb']); assert all(a[k]==od[k] for k in od if k.endswith('.clp'))
        assert new['maxset']<=old['maxset']
        assert [b[:2]+b[5:8] for b in new['bones']]==[b[:2]+b[5:8] for b in old['bones']],'ids/hierarchy/rotations must not change'
        F=fk(new); assert max(np.abs(F[i][1]-b[11:14]).max() for i,b in enumerate(new['bones']))<1e-4,'stored rest positions match the hierarchy'
        z=[]; 
        for b in new['bones']: z.append(np.array(b[2:5])+(z[b[1]] if b[1]>=0 else 0))
        assert max(np.abs(z[i]-b[20:23]).max() for i,b in enumerate(new['bones']))<1e-4
        for L in new['lod']:
            on={}
            for D in L:
                area=np.linalg.norm(np.cross(D['P'][D['I'][:,1]]-D['P'][D['I'][:,0]],D['P'][D['I'][:,2]]-D['P'][D['I'][:,0]]),axis=1).sum()
                nm=new['mesh'][D['mesh']]['name']
                if new['mats'][D['mat']]['name'].startswith('VRoid'):
                    on[nm]=on.get(nm,0)+1; nf=np.cross(D['P'][D['I'][:,1]]-D['P'][D['I'][:,0]],D['P'][D['I'][:,2]]-D['P'][D['I'][:,0]]); s=np.sign((nf*D['N'][D['I']].sum(1)).sum(1)); assert s.mean()<-.95,'winding'; assert np.abs(np.linalg.norm(D['N'],axis=1)-1).max()<.01; assert (D['ex'][:,4:8]==255).all()
                    assert set(D['B'][D['W']>0])<=set(new['mesh'][D['mesh']]['bones'])
                else: assert area==0,'2B still visible'
            assert set(on)=={'VRoid','Body','Broken_Body'} and len(set(on.values()))==1,on
        # height
        A=[D for D in new['lod'][0] if new['mesh'][D['mesh']]['name']=='VRoid']; O=[D for D in old['lod'][0]]
        h=lambda X:(max(D['P'][np.isin(D['B'][:,0],[i for i in range(len(names)) if names[i] in('head','face','jaw')])][:,1].max(initial=-9) for D in X),min(D['P'][:,1].min() for D in X)); hn,ho=h(A),h(O); print(m,'height 2B',ho,'avatar',hn); assert abs((hn[0]-hn[1])-(ho[0]-ho[1]))<.012 and abs(hn[1]-ho[1])<.002
        # proportions kept: avatar limb ratios from the fixture
        p=lambda n:F[ix[n]][1]; d=lambda a,b:np.linalg.norm(p(a)-p(b)); r=d('uaL','faL')/d('thL','knL'); assert abs(r-.21/.34)<.01,r; assert abs(d('faL','haL')/d('knL','ftL')-.2/math.hypot(.35,.02))<.01
        # limb directions equal 2B's
        O_=fk(old)
        for a_,b_ in (('uaL','faL'),('faL','haL'),('thR','knR'),('knR','ftR'),('f10L','f11L')): u=p(b_)-p(a_); v=O_[ix[b_]][1]-O_[ix[a_]][1]; assert u@v/np.linalg.norm(u)/np.linalg.norm(v)>.9995,(a_,b_)
        # physics: the avatar's hair and skirt hang on 2B's simulated bones, laid along them; face bones are untouched
        sim=[i for i,n in enumerate(names) if n.startswith(('hair','sk'))]; mn_=lambda D:new['mats'][D['mat']]['name']; HR=[D for D in A if mn_(D)=='VRoid_3'][0]; SK=[D for D in A if mn_(D)=='VRoid_4'][0]
        for D,ch in ((HR,'hair'),(SK,'sk')): on=np.array([[names[b].startswith(ch) for b in r] for r in D['B']]); s=(D['W']*on).sum(1); print('  ',ch,'share on simulated bones: mean %.2f'%s.mean()); assert s.mean()>.5
        for D in A:
            if D is not HR and D is not SK: assert not np.isin(D['B'][D['W']>0],sim).any()
        low=SK['P'][:,1]<np.percentile(SK['P'][:,1],20); assert np.isin(SK['B'][low][SK['W'][low]>0],[i for i in sim if names[i][0]=='s']).all(),'skirt hem is fully simulated'
        for n in names:
            if n in('face','jaw'): assert np.allclose(new['bones'][ix[n]][2:5],old['bones'][ix[n]][2:5])
            if n.startswith('sk'): assert np.linalg.norm(SK['P']-p(n),axis=1).min()<.045,(n,np.linalg.norm(SK['P']-p(n),axis=1).min())
        assert max(np.linalg.norm(HR['P']-p(f'hair{h}b'),axis=1).min()<.06 for h in range(5))
        P0=pose(new,HR); top=HR['P'][:,1]; sw=dict(rot={i:(.6,0,0) for i in sim if names[i][:2]=='ha' and names[i][-1]!='b'}); mv=np.linalg.norm(pose(new,HR,**sw)-P0,axis=1); back=HR['P'][:,2]<0; q=np.percentile(top[back],[10,97]); print('   hair swing: tips %.3f m, roots %.3f m'%(mv[back&(top<q[0])].mean(),mv[back&(top>q[1])].mean())); assert mv[back&(top<q[0])].mean()>.2 and mv[back&(top>q[1])].mean()<.01
        # motion tracks
        def tr(b): 
            ro,rn=struct.unpack_from('<II',b,12); return [struct.unpack_from('<hBbhhI',b,ro+12*i) for i in range(rn)]
        mo,mn=od['pl0000_test.mot'],a['pl0000_test.mot']; To,Tn=tr(mo),tr(mn); assert mo[To[0][5]:To[0][5]+12]==mn[Tn[0][5]:Tn[0][5]+12],'hip height track untouched'; assert abs(struct.unpack('<f',struct.pack('<I',Tn[1][5]))[0]-new['bones'][ix['faL']][2])<1e-5
        h_=struct.unpack_from('<H',mn,Tn[2][5])[0]; v=-math.ldexp(512+(h_&511),(h_>>9&63)-56); assert abs(v-new['bones'][ix['knL']][3])<.001; assert To[3]==Tn[3]
        # textures
        w,p_=a['pl0000.wta'],t['pl0000.wtp']; n,oo,os,of,oi,on_=struct.unpack_from('<6I',w,8); I=struct.unpack_from(f'<{n}I',w,oi); assert len(set(I))==n
        for i in range(n): at,S=struct.unpack_from('<I',w,oo+4*i)[0],struct.unpack_from('<I',w,os+4*i)[0]; assert at%4096==0 and p_[at:at+4]==b'DDS ' and at+S<=len(p_); f=struct.unpack_from('<I',w,on_+20*i)[0]; assert p_[at+84:at+88]==(b'DXT1' if f==71 else b'DXT5')
        for M in new['mats']:
            if M['name'].startswith('VRoid'): assert all(M['tex'][k] in I for k in ('g_AlbedoMap','g_NormalMap','g_MaskMap')) and M['tex']['g_EnvMap']==0x999 and M['var']['g_AlbedoColor_X']==1 and abs(M['var']['g_Glossiness']-.4)<1e-6
    print('all checks passed')
    if len(sys.argv)>2: render(sys.argv[2],old,new,A,O,w,p_)
def render(out,old,new,A,O,wta,wtp):
    from PIL import Image; import io
    n,oo,os,of,oi,on_=struct.unpack_from('<6I',wta,8); I=struct.unpack_from(f'<{n}I',wta,oi); tex={}
    def T(i): 
        if i not in tex: k=I.index(i); o,s=struct.unpack_from('<I',wta,oo+4*k)[0],struct.unpack_from('<I',wta,os+4*k)[0]; tex[i]=np.asarray(Image.open(io.BytesIO(wtp[o:o+s])).convert('RGB')).astype(float)
        return tex[i]
    H,Wd=620,420
    def draw(W,L,yaw,real,k):
        im=np.full((H,Wd,3),238.); zb=np.full((H,Wd),-9e9); c,s=math.cos(yaw),math.sin(yaw); Ry=np.array([[c,0,s],[0,1,0],[-s,0,c]])
        for D in L:
            P=pose(W,D,**k)@Ry.T; S=np.stack([Wd/2+P[:,0]*330,H-25-P[:,1]*330,P[:,2]],1); tx=T(W['mats'][D['mat']]['tex']['g_AlbedoMap']) if real else np.full((4,4,3),150.); hh,ww=tx.shape[:2]
            for t in D['I']:
                a,b,cc=S[t]; dn=(b[0]-a[0])*(cc[1]-a[1])-(b[1]-a[1])*(cc[0]-a[0])
                if dn<=0: continue   # D3D-style back-face culling for this winding
                x0,x1=int(max(0,min(a[0],b[0],cc[0]))),int(min(Wd-1,max(a[0],b[0],cc[0])))+1; y0,y1=int(max(0,min(a[1],b[1],cc[1]))),int(min(H-1,max(a[1],b[1],cc[1])))+1
                if x1<=x0 or y1<=y0: continue
                y,x=np.mgrid[y0:y1,x0:x1]+.5; w1=((x-a[0])*(cc[1]-a[1])-(y-a[1])*(cc[0]-a[0]))/dn; w2=((b[0]-a[0])*(y-a[1])-(b[1]-a[1])*(x-a[0]))/dn; w0=1-w1-w2; z=w0*a[2]+w1*b[2]+w2*cc[2]; ok=(w0>=-1e-6)&(w1>=-1e-6)&(w2>=-1e-6)&(z>zb[y0:y1,x0:x1])
                if not ok.any(): continue
                uv=D['UV'][t]; u=w0*uv[0,0]+w1*uv[1,0]+w2*uv[2,0]; v=w0*uv[0,1]+w1*uv[1,1]+w2*uv[2,1]; N=np.cross(P[t[1]]-P[t[0]],P[t[2]]-P[t[0]]); sh=.55+.45*abs(N[2])/(np.linalg.norm(N)+1e-12)
                col=tx[(v*hh).astype(int)%hh,(u*ww).astype(int)%ww]*sh; zb[y0:y1,x0:x1][ok]=z[ok]; im[y0:y1,x0:x1][ok]=col[ok]
        return im
    act=dict(rot={ix['uaL']:(.2,-.4,.9),ix['faL']:(0,-1.2,0),ix['uaR']:(0,.6,.3),ix['faR']:(0,.9,0),ix['thL']:(-1.0,0,.03),ix['knL']:(1.1,0,0),ix['thR']:(.35,0,-.03),ix['knR']:(.4,0,0),ix['sp2']:(.15,.3,0),ix['head']:(0,.4,0),**{ix[f'hair{h}']:(.45,0,0) for h in range(5)},**{ix[f'sk{k}a']:(.1-.7*max(0,math.cos(math.pi*(k+.5)/4)),.2,0) for k in range(8)},**{ix[f'sk{k}b']:(.25,0,0) for k in range(8)}},pos={ix['hip']:np.array([0,.93,0])})
    rows=[draw(old,O,.5,False,{}),draw(new,A,.5,True,{}),draw(old,O,.7,False,act),draw(new,A,.7,True,act)]; Image.fromarray(np.concatenate(rows,1).clip(0,255).astype(np.uint8)).save(out)
main()
