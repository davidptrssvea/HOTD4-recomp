import asyncio,subprocess,sys
import internet as m
import network as n
async def check_pair():
    q=asyncio.Queue()
    def report(item):
        if isinstance(item,tuple) and item[0]=='invite':
            q.put_nowait(item[1])
        else: pass
    v=n.version()
    ticks=1200
    async with asyncio.TaskGroup() as group:
        a=group.create_task(m.session('',n.defaults,report,v,ticks))
        code=await asyncio.wait_for(q.get(),30)
        b=group.create_task(m.session(code,n.defaults,report,v,ticks))

    assert a.result()==b.result() and a.result()[1]==0
    from verify import compare
    compare(n.root/'runs'/str(a.result()[0]),ticks)
