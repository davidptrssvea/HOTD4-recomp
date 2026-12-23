from pathlib import Path
import tempfile,sys,time,threading,subprocess,re,os
from unittest.mock import patch
import network as n
import tkinter as tk
if len(sys.argv)==1:
 with tempfile.TemporaryDirectory() as tmp:
  procs=[]
  try:
   for seat in ('1','2'):
    procs.append(subprocess.Popen([sys.executable,__file__,seat,tmp],creationflags=subprocess.CREATE_NO_WINDOW))
   assert [p.wait(timeout=550) for p in procs]==[0,0]
   run=Path((Path(tmp)/'session').read_text())
   subprocess.run([sys.executable,str(n.package/'multiplayer/verify.py'),str(run),'600'],check=True)
  finally:
   for p in procs:
    if p.poll() is None:p.terminate()
 sys.exit()
seat=int(sys.argv[1])
tmp=Path(sys.argv[2])
pin=tmp/'pin'
host=n.host
play=n.play
original=n.root
def hidden(s,sid,k,opt,stop,status):
 assert k==seat
 if k==1:(tmp/'session').write_text(str(original/'runs'/str(sid)))
 return play(s,sid,k,opt,stop,status,600)
with patch.object(n,'host',lambda *args:host(*args,bind='127.0.0.1')),patch.object(n,'play',hidden),patch.object(tk.Tk,'deiconify',lambda self:None),patch.object(tk.Tk,'mainloop',lambda self:None):
 import launcher as a
 import internet
 run=internet.run
 internet.run=lambda *args:run(*args,qa=600)
 a.path=tmp/str(seat)
 def wait(check,limit=15):
  t=time.monotonic()
  while not check():
   if time.monotonic()-t>limit:raise TimeoutError(a.status.cget('text'))
   a.ui.update()
   time.sleep(.025)
 try:
  assert a.ui.state()=='withdrawn'
  for key,val in n.defaults.items():
   if key!='shake':a.fields[key][0].set(val)
  for key,val in dict(device='Sinden' if seat==1 else 'Gun4IR',window='850x480' if seat==1 else '1020x576',af=0 if seat==1 else 2,style=n.styles[seat],offsetX=8 if seat==1 else 0,offsetY=0 if seat==1 else -6,scaleY=96 if seat==1 else 100,grenade='Middle' if seat==1 else 'Mouse 4').items():a.fields[key][0].set(val)
  if seat==1:
   a.buttons[3].invoke()
   wait(lambda:a.invitation.get(),35)
   with patch.object(a.ui,'clipboard_clear'),patch.object(a.ui,'clipboard_append') as capture:
    a.copy.invoke()
    pin.write_text(capture.call_args.args[0])
  else:
   wait(lambda:pin.exists() and pin.stat().st_size>80,40)
   with patch.object(a.ui,'clipboard_get',return_value=pin.read_text()):
    a.buttons[4].invoke()
  wait(lambda:'Session ' in a.status.cget('text'),55)
  sid=a.status.cget('text').split('Session ')[-1]
  if seat==1:(tmp/'session').write_text(str(original/'runs'/sid))
  assert not a.invitation.get()
  wait(lambda:not a.busy,520)
  print('Final UI',seat,a.status.cget('text'),flush=True)
  assert a.status.cget('text')=='Game closed'
 finally:
  a.stop.set()
  a.close()
