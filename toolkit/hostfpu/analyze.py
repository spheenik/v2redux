import sys, json, collections
name = sys.argv[1]
RN = {'fr014':3,'flybye':3,'fr08':3,'fr019':4,'candytron':4,'brullwurfel':4,'kkrieger':4,'12dolls':4}[name]
hascomp = name != 'fr08'
rev_names = (['revtime','highcut','vol'] if RN==3 else ['revtime','highcut','lowcut','vol'])
pn = rev_names + ['mdamount','mdfb','mdllength','mdrlength','mdmrate','mdmdepth','mdmphase','vlowcut','vhighcut']
if hascomp: pn += ['cmode','cstereo','cautogain','clookahead','cthreshold','cratio','cattack','crelease','coutgain']
wn = ['rv_gainc0','rv_gainc1','rv_gainc2','rv_gainc3','rv_gaina0','rv_gaina1','rv_gainin','rv_damp','rv_lowcut']
wn += ['md_db1','md_db2','md_dbufmask','md_dbptr','md_db1offs','md_db2offs','md_mcnt','md_mfreq','md_mphase','md_mmaxoffs','md_fbval','md_dryout','md_effout']
if hascomp: wn += ['cp_mode','cp_oldmode','cp_invol','cp_ratio','cp_outvol','cp_attack','cp_release','cp_dblen','cp_dbcnt','cp_curgain1','cp_curgain2','cp_pkval1','cp_pkval2','cp_rmscnt','cp_rmsval1','cp_rmsval2','cp_dbuf0']
wn += ['lcfreq','hcfreq']
STATE = {'md_db1','md_db2','md_dbptr','md_mcnt','cp_oldmode','cp_dbcnt','cp_curgain1','cp_curgain2','cp_pkval1','cp_pkval2','cp_rmscnt','cp_rmsval1','cp_rmsval2','cp_dbuf0'}
NW = len(wn)
S = collections.defaultdict(dict); T = collections.defaultdict(dict); X = collections.defaultdict(list); I = {}
cpu = ''
for line in open('out_%s.txt'%name):
    if line.startswith('# CPU'): cpu = line[7:].strip(); continue
    if line[0]=='#': continue
    f = line.split()
    if f[0]=='I': I[f[1]] = f[2:]
    elif f[0]=='S':
        cw,b,p,v = f[1],int(f[2]),int(f[3]),int(f[4]); S[cw][(b,p,v)] = [int(x,16) for x in f[5:]]
        assert len(f[5:])==NW
    elif f[0]=='T':
        T[f[1]][(int(f[2]),int(f[3]),int(f[4]))] = (int(f[5],16),int(f[6],16))
    elif f[0]=='X':
        i = f.index(':'); X[f[1]].append(([int(x,16) for x in f[2:i]],[int(x,16) for x in f[i+1:]]))
cws = list(S.keys()); GN = len(pn)
# dependency map per cw
deps = {}
for cw in cws:
    d = {}
    for w in range(NW):
        if wn[w] in STATE: continue
        ps = set()
        for b in range(3):
            for p in range(GN):
                vals = {S[cw][(b,p,v)][w] for v in range(128)}
                if len(vals)>1: ps.add(p)
        d[w] = sorted(ps)
    deps[cw] = d
out = {'cpu':cpu,'image':name,'param_names':pn,'word_names':wn,'cws':cws,'init':I,'deps':{}, 'tables':{}, 'outvol3d':{}, 'validation':{}}
for cw in cws:
    out['deps'][cw] = {wn[w]:[pn[p] for p in ps] for w,ps in deps[cw].items() if ps}
    # tables: single-dep words, baseline 0
    tb = {}
    for w,ps in deps[cw].items():
        if len(ps)==1:
            p = ps[0]; tb[wn[w]] = {'param':pn[p],'values':['%08x'%S[cw][(0,p,v)][w] for v in range(128)]}
    out['tables'][cw] = tb
    if hascomp:
        o3 = {}
        for ag in (0,1):
            o3['autogain%d'%ag] = {'invol_by_threshold':['%08x'%T[cw][(ag,t,0)][0] for t in range(128)],
              'outvol[threshold][outgain]':[['%08x'%T[cw][(ag,t,o)][1] for o in range(128)] for t in range(128)]}
        out['outvol3d'][cw] = o3
    # validation: random vectors
    mism = collections.Counter(); tot = 0; multi = {}
    for g,w_ in X[cw]:
        tot += 1
        for w,ps in deps[cw].items():
            if wn[w] in STATE: continue
            if len(ps)==0:
                if w_[w]!=S[cw][(0,0,0)][w]: mism[wn[w]] += 1
            elif len(ps)==1:
                if w_[w]!=S[cw][(0,ps[0],g[ps[0]])][w]: mism[wn[w]] += 1
            else:
                if wn[w]=='cp_outvol':
                    ag = 1 if g[pn.index('cautogain')] else 0
                    # autogain is fistp -> integer in 0..127; nonzero => 1.0 path
                    if w_[w]!=T[cw][(ag,g[pn.index('cthreshold')],g[pn.index('coutgain')])][1]: mism[wn[w]] += 1
                else:
                    key = tuple(g[p] for p in ps); multi.setdefault(wn[w],{}); 
                    if multi[wn[w]].setdefault(key,w_[w])!=w_[w]: mism[wn[w]] += 1
    out['validation'][cw] = {'rows':tot,'mismatches':dict(mism),'multi_dep_words':{wn[w]:[pn[p] for p in ps] for w,ps in deps[cw].items() if len(ps)>1}}
json.dump(out, open('tbl_%s.json'%name,'w'))
print('== ',name,cpu)
for cw in cws:
    print(' cw',cw,'init',I[cw])
    for w,ps in deps[cw].items():
        if ps: print('   %-12s <- %s'%(wn[w],','.join(pn[p] for p in ps)))
    print('   validation',out['validation'][cw])
