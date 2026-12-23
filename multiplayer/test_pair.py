import asyncio,subprocess,sys
import internet as m
import network as n
async def test():
    q=asyncio.Queue()
    def report(item):
        if isinstance(item,tuple) and item[0]=='invite':
            q.put_nowait(item[1])
        else: print(item,flush=True)
    v=n.version()
    ticks=int(sys.argv[1])
    async with asyncio.TaskGroup() as group:
        a=group.create_task(m.session('',n.defaults,report,v,ticks))
        code=await asyncio.wait_for(q.get(),30)
        b=group.create_task(m.session(code,n.defaults,report,v,ticks))
    print(a.result(),b.result())
    assert a.result()==b.result() and a.result()[1]==0
    subprocess.run([sys.executable,str(n.package/'multiplayer/verify.py'),str(n.root/'runs'/str(a.result()[0])),str(ticks)],check=True)
asyncio.run(test())

