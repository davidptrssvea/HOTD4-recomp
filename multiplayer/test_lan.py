from pathlib import Path
import tempfile,sys,socket,time
from unittest.mock import patch
import network
import tkinter as tk
from concurrent.futures import ThreadPoolExecutor
with tempfile.TemporaryDirectory() as tmp,socket.socket() as test:
 test.bind(('127.0.0.1',0))
 network.PORT=test.getsockname()[1]
 test.close()
 network.root=Path(tmp)
 orig=network.host
 scan=network.discover
 def host(*args):return orig(*args,bind='127.0.0.1')
 def find(stop):return scan(stop,'127.0.0.1')
 with patch.object(network,'host',host),patch.object(network,'discover',find),patch.object(tk.Tk,'deiconify',lambda self:None),patch.object(tk.Tk,'mainloop',lambda self:None):
  import launcher as a
  assert a.ui.state()=='withdrawn'
  def wait(check,limit=9):
   t=time.monotonic()
   while not check():
    if time.monotonic()-t>limit:raise TimeoutError(a.status.cget('text'))
    a.ui.update()
    time.sleep(.025)
  a.fields['device'][0].set('Sinden')
  a.fields['offsetX'][0].set(400)
  a.buttons[0].invoke()
  assert not a.busy and 'offsetX' in a.status.cget('text')
  a.fields['offsetX'][0].set(9)
  a.buttons[0].invoke()
  wait(lambda:'PIN ' in a.status.cget('text'))
  assert 'Sinden' in a.path.read_text() and a.ui.state()=='withdrawn'
  a.cancel.invoke()
  wait(lambda:not a.busy)
  print('Host, PIN, cancel, validation and local preferences PASS')
  ready=network.threading.Event()
  stop=network.threading.Event()
  with ThreadPoolExecutor(1) as pool:
   f=pool.submit(host,'456123',network.version(),stop,lambda msg:ready.set())
   try:
    assert ready.wait(3)
    a.buttons[2].invoke()
    wait(lambda:not a.busy)
    assert a.ip.get()=='127.0.0.1'
    a.pin.insert(0,'111111')
    a.buttons[1].invoke()
    wait(lambda:not a.busy)
    assert 'Wrong PIN' in a.status.cget('text')
    print('Find LAN and Join Game with invalid PIN PASS')
   finally:
    stop.set()
    a.close()
