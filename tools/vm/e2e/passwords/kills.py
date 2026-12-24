# kills.py N: as root in the machine. Passwords saves without a pause and at a random moment lord-vault, lord-server or both die
# (SIGKILL). The vault's file has to open with keepassxc-cli with every item whose save had been answered; and the next unlock too.
import json,os,random,signal,subprocess,sys,threading,time
N=int(sys.argv[1]); random.seed(int(sys.argv[2]) if len(sys.argv)>2 else 5); PW="lordos-prueba-1\n"
F=[l[5:].strip() for l in open("/home/bea/.local/share/lordos/vault/place") if l.startswith("path ")][0]; print("vault",F)
E="/opt/lordos-vm-e2e/tools/vm/e2e/"
def sh(c): return subprocess.run(c,shell=True,capture_output=True,text=True).stdout
def lc(js,t=60):
    r=subprocess.run(["python3","-I",E+"lc.py","bea","-",str(t)],input=js,capture_output=True,text=True)
    try: d=json.loads(r.stdout)
    except Exception: return {"error":"no answer"}
    return d["value"] if d.get("ok") else {"error":d.get("error")}
Q='const q=(o,a)=>sdk.vaultRequest(o,a);'
def pids(what): return [int(x) for x in sh("pgrep -u bea -x %s"%what).split()]
def unlock():
    for _ in range(20):
        r=lc(Q+'const s=(await q("status")).main; if(s.unlocked) return "open"; await q("unlock",{method:"password",password:"lordos-prueba-1"}); return "open"')
        if r=="open": return True
        time.sleep(1)
    print("can't unlock",r); return False
allsaved=[]; bad=0
for i in range(N):
    if not unlock(): bad+=1; break
    log="/home/bea/.e2e/kill-%d"%i
    js=Q+'const o=[]; for(let i=0;i<60;i++){ const t="k%d-"+i; await q("save",{entry:{title:t,cat:"internet",f:[{k:"username",t:"text",v:"ana"}],tags:[]}}); o.push(t); lord.fs.write("%s",o.join("\\n")); } return 1'%(i,log)
    th=threading.Thread(target=lc,args=(js,12)); th.start(); time.sleep(0.8+random.random()*3)
    who=("vault","server","both")[i%3]
    if who!="server":
        for p in pids("lord-vault"): os.kill(p,signal.SIGKILL)
    if who!="vault":
        for p in [int(x) for x in sh("systemctl show -p MainPID --value vm-e2e-bea").split() if x!="0"]: os.kill(p,signal.SIGKILL)
        time.sleep(.5); sh("systemctl reset-failed vm-e2e-bea; sh %ssession.sh start bea"%E)
    saved=open(log).read().split("\n") if os.path.exists(log) else []; allsaved+=[s for s in saved if s]
    r=subprocess.run(["sudo","-u","bea","keepassxc-cli","ls","-R","-f",F],input=PW,capture_output=True,text=True)
    have={x.split("/")[-1] for x in r.stdout.split("\n")}; lost=[s for s in allsaved if s not in have]
    left=[x for x in os.listdir(os.path.dirname(F)) if "tmp" in x]
    if r.returncode or lost: bad+=1; print(i,who,"BAD",r.returncode,len(lost),lost[:4],left,flush=True)
    th.join()
unlock(); s=lc(Q+'const s=(await q("status")).main; return [s.count,s.waiting||null,s.conflicts||0,s.damaged||null,s.unmerged||0,(s.place||{}).beside||null]')
print("kills",N,"saved",len(allsaved),"bad",bad,"at the end",s,[x for x in os.listdir(os.path.dirname(F))],flush=True)
