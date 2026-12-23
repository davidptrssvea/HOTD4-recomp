import asyncio as a,threading
import internet as m
from network import LobbyError,version
async def test():
 for bad in ['','H4-2-','x'*5000,'H4-2-'+'A'*98,'http://127.0.0.1']:
  try:m.parse(bad)
  except LobbyError:continue
  raise AssertionError('invalid invite accepted')
 print('Invalid invitations PASS')
 v=version()
 for case in ('cancel','mismatch'):
  queue=a.Queue()
  stop=threading.Event()
  def report(x):
   if isinstance(x,tuple):queue.put_nowait(x[1])
  host=a.create_task(m.run('',{},report,v,stop))
  code=await a.wait_for(queue.get(),35)
  if case=='cancel':
   stop.set()
   results=await a.gather(host,return_exceptions=True)
   assert str(results[0])=='Stopped',results
  else:
   results=await a.gather(host,m.run(code,{},report,v[:-1]+b'!',stop),return_exceptions=True)
   assert all('Version mismatch' in str(x) for x in results),results
  print(case,'PASS')
a.run(test())
