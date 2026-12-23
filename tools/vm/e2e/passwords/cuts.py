# cuts.py FS N [seed]: as root in the machine. The vault is /media/bea/PEN/v.kdbx, on a disk of its own (dm over /dev/sdb), and
# Passwords saves all the time. At N random moments the disk is copied as it is that very instant (dm suspended without
# flushing nor freezing the file system: what a power cut leaves). In each copy: it mounts, the vault is there, it opens with
# keepassxc-cli, and it has every item whose save had been answered before the cut.
import json,os,random,shutil,subprocess,sys,threading,time
FS,N=sys.argv[1],int(sys.argv[2]); random.seed(int(sys.argv[3]) if len(sys.argv)>3 else 1)
SZ={"btrfs":120}.get(FS,48); PW="lordos-prueba-1\n"; M="/media/bea/PEN"; F=M+"/v.kdbx"; SEED="/root/seed.kdbx"
def sh(c,ok=True):
    r=subprocess.run(c,shell=True,capture_output=True,text=True)
    if ok and r.returncode: print("SH",c,r.stderr[-300:]); sys.exit(1)
    return r.stdout
def lc(js,t=60):
    r=subprocess.run(["python3","-I","/opt/lordos-vm-e2e/tools/vm/e2e/lc.py","bea","-",str(t)],input=js,capture_output=True,text=True)
    try: d=json.loads(r.stdout)
    except Exception: return {"error":"no answer"}
    return d["value"] if d.get("ok") else {"error":d.get("error")}
Q='const q=(o,a)=>sdk.vaultRequest(o,a);'
def disk():
    sh("umount /mnt/cut 2>/dev/null; umount -l %s 2>/dev/null; sleep .3; dmsetup remove -f cutdisk 2>/dev/null; true"%M)
    sh("wipefs -aq /dev/sdb; echo '0 %d linear /dev/sdb 0' | dmsetup create cutdisk"%(SZ*2048))
    sh({"ext4":"mkfs.ext4 -qF -L PEN","btrfs":"mkfs.btrfs -qf -L PEN","vfat":"mkfs.vfat -n PEN","exfat":"mkfs.exfat -L PEN"}[FS]+" /dev/mapper/cutdisk")
    uid=sh("id -u bea").strip()
    sh("mkdir -p %s /mnt/cut; mount %s /dev/mapper/cutdisk %s"%(M,"-o uid=%s,gid=%s,umask=077"%(uid,uid) if FS in("vfat","exfat") else "",M))
    if FS in("ext4","btrfs"): sh("chown bea: %s"%M)
if sys.argv[2]=="0": disk(); print("disk ready",FS); sys.exit(0)
if len(sys.argv)>4: lc(Q+'await q("lock"); return 1'); shutil.copy(F,SEED); disk(); shutil.copy(SEED,F); sh("chown bea: %s 2>/dev/null; sync"%F,False); time.sleep(3)
r=lc(Q+'const s=(await q("status")).main; return s')
if not r.get("unlocked"):
    r=lc(Q+'return await q("unlock",{method:"password",password:"lordos-prueba-1"})'); print("unlock",r)
saved=[]; stop=False; err=[0]
def saver():
    # one command that saves without a pause and leaves what was answered in a file, with the moment
    while not stop:
        k=len(saved); r=lc(Q+'const o=[]; for(let i=0;i<25;i++){ const t="s%d-"+i; await q("save",{entry:{title:t,cat:"internet",f:[{k:"username",t:"text",v:"ana"}],tags:[]}}); const st=(await q("status")).main; o.push([t,Date.now()/1000,!!st.waiting]); } const l=(await q("list")).entries; for(const e of l) if(!e.trash&&!o.some((x)=>x[0]===e.title)) {} return o'%k,120)
        if isinstance(r,dict): err[0]+=1; print("saver",r,flush=True); time.sleep(2); continue
        saved.extend(r)
        # it doesn't grow without end
        lc(Q+'const l=(await q("list")).entries.filter(e=>/^s/.test(e.title)); if(l.length>150) for(const e of l.slice(0,0)) {} return l.length')
th=threading.Thread(target=saver); th.start(); time.sleep(3)
cuts=[]
for i in range(N):
    time.sleep(random.random()*1.1)
    sh("dmsetup suspend --nolockfs --noflush cutdisk"); t=time.time()
    sh("dd if=/dev/sdb of=/var/tmp/cut-%d.img bs=4M count=%d iflag=direct conv=sparse status=none"%(i,SZ//4)); sh("dmsetup resume cutdisk"); cuts.append(t)
stop=True; th.join()
bad={"mount":0,"gone":0,"unread":0,"lost":0}; checked=0; tmp=0
for i,t in enumerate(cuts):
    img="/var/tmp/cut-%d.img"%i
    if FS in("vfat","exfat"): sh("fsck.%s -%s %s"%(FS,"a" if FS=="vfat" else "p",img),False)
    r=subprocess.run("mount -o loop%s %s /mnt/cut"%(",nouuid" if FS=="xfs" else "",img),shell=True,capture_output=True,text=True)
    if r.returncode: bad["mount"]+=1; print("cut",i,"mount",r.stderr.strip()); continue
    f=[x for x in os.listdir("/mnt/cut") if x.startswith("v.kdbx") or "lordos-tmp" in x]; tmp+=len(f)>1
    if "v.kdbx" not in f: bad["gone"]+=1; print("cut",i,"gone",f)
    else:
        r=subprocess.run(["keepassxc-cli","ls","-R","-f","/mnt/cut/v.kdbx"],input=PW,capture_output=True,text=True)
        if r.returncode: bad["unread"]+=1; print("cut",i,"unread",os.path.getsize("/mnt/cut/v.kdbx"),r.stderr.strip()[-120:],f)
        else:
            have={x.split("/")[-1] for x in r.stdout.split("\n")}; must=[x for x in saved if x[1]<t-0.02 and not x[2]]; checked+=len(must)
            lost=[x for x in must if x[0] not in have]
            if lost: bad["lost"]+=1; print("cut",i,"lost",len(lost),[round(t-x[1],3) for x in lost][:5])
    sh("umount /mnt/cut"); os.unlink(img)
print(FS,"cuts",N,"saves",len(saved),"checks",checked,"with a temporary",tmp,"bad",bad,"errors",err[0],flush=True)
