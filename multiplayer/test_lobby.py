import network as n
from network import *
from unittest.mock import patch
from concurrent.futures import ThreadPoolExecutor
class Dummy:
 def __init__(self):self.stopped=False;self.pid=0
 def poll(self):return None if not self.stopped else 0
 def terminate(self):self.stopped=True
 def wait(self,timeout=None):
  if not self.stopped:raise subprocess.TimeoutExpired('stub',timeout)
  return 0
ip='127.0.0.1'
for addr in ['8.8.8.8','224.0.0.1','0.0.0.0','255.255.255.255']:assert not private(addr)
for addr in ['192.168.10.2','10.1.1.1','172.31.5.20',ip]:assert private(addr)
print('Address checks PASS')
with socket.socket() as test:
 test.bind((ip,0));n.PORT=test.getsockname()[1]
for action in ['drop','leave','stop','bad','timeout']:
 stop=threading.Event()
 ready=threading.Event()
 dummy=Dummy()
 def serve():
  c,sid=host('123456',b'Test',stop,lambda msg:ready.set(),ip)
  with c:
   try:play(c,sid,1,{},stop,lambda msg:None)
   except (LobbyError,OSError) as exc:return str(exc)
 with ThreadPoolExecutor(1) as pool,patch.object(n,'launch',return_value=dummy):
  f=pool.submit(serve)
  assert ready.wait(3)
  c,sid=join(ip,'123456',b'Test')
  with c:
   assert line(c).startswith(b'PING ')
   if action=='leave':send(c,b'EXIT 0')
   if action=='stop':stop.set()
   if action=='drop':c.close()
   if action=='bad':send(c,b'?'*170)
   reason=f.result(timeout=12)
  assert dummy.stopped and reason,action
  print(action,'PASS',reason)
print('PASS lobby tests')
