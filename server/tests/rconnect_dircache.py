#!/usr/bin/env python3
# rconnect_dircache.py — what lan/rconnect.c's --dir-cache-time costs and brings: `rclone mount` as Connect to Server starts
# it, against rclone's own WebDAV, SFTP or FTP server behind a proxy 250 ms away (both ways) at 1 MB/s, with several values
# at once. For each: a listing's time and the traffic while a folder four levels down is listed every 5 s (as Files does),
# how long a file made on the server takes to show, and a read after 35 s without one. Everything in /tmp/dct, on
# 127.0.0.1. By hand, about 7 minutes: python3 tests/rconnect_dircache.py webdav|sftp|ftp (docs/FILES.md has the table).
# Needs lordos-rclone and fusermount3.
import asyncio, os, subprocess, sys, threading, time
R='/usr/lib/lordos/rclone/rclone'; B='/tmp/dct'; TS=['5s','10s','15s','30s','5m']
kind=sys.argv[1]; MNT={}
os.makedirs(B,exist_ok=True)
src=f'{B}/src-{kind}'
os.makedirs(f'{src}/a/b/c/d',exist_ok=True); os.makedirs(f'{src}/big',exist_ok=True)
for i in range(200): open(f'{src}/a/b/c/d/file-{i:04}.txt','w').write('x'*100)
for i in range(2000): open(f'{src}/big/document-{i:05}.txt','w').write('x')
base={'webdav':21000,'sftp':22000,'ftp':23000}[kind]
extra=['--passive-port','23100-23900'] if kind=='ftp' else []
srv=subprocess.Popen([R,'serve',kind,src,'--addr',f'127.0.0.1:{base}','--user','u','--pass','p','--dir-cache-time','1s','--config','/dev/null']+extra,stdout=subprocess.DEVNULL,stderr=open(f'{B}/srv-{kind}.log','w'))
cnt={}
async def pump(r,w,key,up):
    q=asyncio.Queue()
    async def send():
        while True:
            t,d=await q.get()
            dt=t-time.monotonic()
            if dt>0: await asyncio.sleep(dt)
            if d is None:
                try: w.close()
                except Exception: pass
                return
            if not up: await asyncio.sleep(len(d)/1e6)
            w.write(d)
            try: await w.drain()
            except Exception: return
    s=asyncio.ensure_future(send())
    try:
        while True:
            d=await r.read(65536)
            if not d: break
            c=cnt[key]; c[0]+=len(d)
            if up: c[1]+=d.count(b'PROPFIND ')
            await q.put((time.monotonic()+.125,d))
    except Exception: pass
    await q.put((time.monotonic()+.125,None))
async def handle(r,w,key):
    a,b=await asyncio.open_connection('127.0.0.1',base)
    await asyncio.gather(pump(r,b,key,True),pump(a,w,key,False))
async def main():
    for i,T in enumerate(TS):
        cnt[T]=[0,0]; await asyncio.start_server(lambda r,w,k=T:handle(r,w,k),'127.0.0.1',base+1+i)
    await asyncio.Event().wait()
time.sleep(1.5); threading.Thread(target=lambda:asyncio.run(main()),daemon=True).start(); time.sleep(.5)
ob=subprocess.run([R,'obscure','p'],capture_output=True,text=True).stdout.strip()
def ls(p):
    t=time.monotonic(); n=0
    for e in os.scandir(p): e.stat(follow_symlinks=False); n+=1
    return (time.monotonic()-t)*1000,n
def run(i,T):
    port=base+1+i; m=f'{B}/m-{kind}-{T}'; os.makedirs(m,exist_ok=True)
    cfg=f'{B}/{kind}-{T}.conf'
    open(cfg,'w').write({'webdav':f'[r]\ntype = webdav\nurl = http://127.0.0.1:{port}/\nvendor = other\nuser = u\npass = {ob}\n','sftp':f'[r]\ntype = sftp\nhost = 127.0.0.1\nport = {port}\nuser = u\npass = {ob}\nshell_type = none\n','ftp':f'[r]\ntype = ftp\nhost = 127.0.0.1\nport = {port}\nuser = u\npass = {ob}\n'}[kind])
    p=subprocess.Popen([R,'mount','r:',m,'--config',cfg,'--vfs-cache-mode','writes','--contimeout','8s','--low-level-retries','2','--retries','1','--dir-cache-time',T,'--cache-dir',f'{B}/cache-{kind}-{T}'],stderr=open(f'{B}/mnt-{kind}-{T}.log','w'))
    for _ in range(200):
        if os.path.ismount(m): break
        time.sleep(.1)
    d=f'{m}/a/b/c/d'; out={}
    first=ls(d)[0]
    c0=list(cnt[T]); slow=[]; t0=time.monotonic()
    while time.monotonic()-t0<120: slow.append(ls(d)[0]); time.sleep(max(0,5-slow[-1]/1000))
    poll=(cnt[T][0]-c0[0],cnt[T][1]-c0[1])
    seen=[]
    for k in range(3):
        if T=='5m' and k: break
        ls(d); f=f'new-{T}-{k}'; open(f'{src}/a/b/c/d/{f}','w').write('n'); t=time.monotonic()
        while f not in os.listdir(d):
            time.sleep(.5)
            if time.monotonic()-t>320: break
        seen.append(time.monotonic()-t)
    time.sleep(35); t=time.monotonic(); open(f'{d}/file-0100.txt').read(); idle=(time.monotonic()-t)*1000
    t=time.monotonic(); open(f'{d}/file-0101.txt').read(); warm=(time.monotonic()-t)*1000
    b1=ls(f'{m}/big'); time.sleep(35); c0=cnt[T][0]; b2=ls(f'{m}/big'); bb=cnt[T][0]-c0
    b3=ls(f'{m}/big')
    print(f'{kind} {T:>4} first {first:.0f} ms | 120 s shown: {poll[0]/1024:.0f} KB {poll[1]} PROPFIND, list median {sorted(slow)[len(slow)//2]:.0f} max {max(slow):.0f} ms | seen after {" ".join(f"{x:.1f}" for x in seen)} s | read after 35 s idle {idle:.0f} ms, next {warm:.0f} ms | 2000 files {b1[0]:.0f} ms, after 35 s {b2[0]:.0f} ms {bb/1024:.0f} KB, again {b3[0]:.0f} ms',flush=True)
    subprocess.run(['fusermount3','-uz',m]); p.wait()
th=[threading.Thread(target=run,args=(i,T)) for i,T in enumerate(TS)]
[t.start() for t in th]; [t.join() for t in th]; srv.terminate()
print(kind,'END',flush=True)
