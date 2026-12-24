# turns.py: runs in the machine as root. Passwords (the session's own lord-vault) and keepassxc-cli saving the same file in turns
import json,os,pwd,subprocess,sys,time,random
F="/home/bea/Contraseñas/Contraseñas.kdbx"; PW="lordos-prueba-1\n"
def lc(js,t=60):
    r=subprocess.run(["python3","-I","/opt/lordos-vm-e2e/tools/vm/e2e/lc.py","bea","-",str(t)],input=js,capture_output=True,text=True)
    d=json.loads(r.stdout); 
    if not d.get("ok"): print("LC",d); return None
    return d["value"]
def kp(*a,extra=""):
    r=subprocess.run(["sudo","-u","bea","keepassxc-cli",*a],input=PW+extra,capture_output=True,text=True); return r
PRE='const q=(o,a)=>sdk.vaultRequest(o,a);'
N=int(sys.argv[1]) if len(sys.argv)>1 else 15
random.seed(int(sys.argv[2]) if len(sys.argv)>2 else 1); want={}; bad=0; tn=time.time()
def titles():
    v=lc(PRE+'const r=await q("list"); return r.entries.filter(e=>!e.trash).map(e=>[e.title,e.sub,e.id])'); return {x[0]:(x[1],x[2]) for x in v or []}
for i in range(N):
    who=random.choice("ABC"); t="t%d-%d"%(int(tn)%1000,i)
    par=None
    if who=="C" and random.random()<.7:
        par=subprocess.Popen(["sudo","-u","bea","keepassxc-cli","add","-u","luis","-p",F,"/there-"+t],stdin=subprocess.PIPE,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,text=True)
        par.stdin.write(PW+"pw-%s\npw-%s\n"%(t,t)); par.stdin.flush(); time.sleep(random.random()*1.2)
    if who in "AC":      # here
        r=lc(PRE+'const r=await q("save",{entry:{title:"here-%s",cat:"internet",f:[{k:"username",t:"text",v:"ana"},{k:"password",t:"hidden",v:"pw-%s"}],tags:[]}}); return r'%(t,t)); want["here-"+t]="ana"
        if not r: bad+=1
    if par:
        par.stdin.close()
        if par.wait(): print("cli add at once",par.returncode); bad+=1
        else: want["there-"+t]="luis"
    elif who in "BC":      # there, at the same time or just after
        r=kp("add","-u","luis","-p",F,"/there-"+t,extra="pw-%s\npw-%s\n"%(t,t))
        if r.returncode: print("cli add",r.stderr); bad+=1
        else: want["there-"+t]="luis"
    if want and random.random()<.4:   # the other edits one of ours
        k=random.choice(list(want)); pa=[x for x in kp("ls","-R","-f",F).stdout.split("\n") if x.split("/")[-1]==k]; r=kp("edit","-u","edit%d"%i,F,"/"+(pa[0] if pa else k))
        if r.returncode: print("cli edit",k,r.stderr.strip()[-200:])
        else: want[k]="edit%d"%i
    time.sleep(random.choice([0,0.5,2.5]))
time.sleep(4)
h=titles(); st=lc(PRE+'const r=await q("status"); return r.main')
o=[x.split("/")[-1] for x in kp("ls","-R","-f",F).stdout.split("\n")]
for k,u in want.items():
    if k not in h: print("LOST HERE",k); bad+=1
    elif h[k][0]!=u: print("other user here",k,h[k][0],u); bad+=1
    if k not in o: print("LOST THERE",k); bad+=1
print(len(want),"items,",bad,"wrong;",{k:st.get(k) for k in("waiting","conflicts","damaged","otherKey","readOnly","unmerged","count")})
