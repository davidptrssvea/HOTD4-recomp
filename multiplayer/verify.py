from pathlib import Path
import re,sys
def compare(run,limit):
    def read(seat):
     data=(run/seat/'game.log').read_bytes().decode('ascii','replace')
     assert 'mismatch tick' not in data and '[exit] process is exiting' in data,seat
     assert '[sync] both players ready' in data
     rows=[]
     for kind in ('sync','grant','end'):
      found=re.findall(r'\['+kind+r'\] tick=(\d+) ([^\r\n]+)',data)
      assert [int(t) for t,_ in found]==([limit] if kind=='end' else list(range(0,limit+1,60))), (seat,kind,len(found))
      rows.append(found)
     return rows
    a,b=read('P1'),read('P2')
    for left,right in zip(a,b):
     for x,y in zip(left,right):
      assert x==y,(x,y)
    states,inputs,end=a
    for seat in ('p1','p2'):
     assert len({re.search(seat+r'=(\w+)',s)[1] for t,s in inputs})>10
    msg=f"""PASS   HOTD 4 Rev A | two local game processes | Iroh
    Session {run.name} | automated input
    Synchronized steps {limit}
    Identical game checkpoints {len(states)} (every 60 ticks including tick zero)
    Identical input checkpoints {len(inputs)} (two independent control streams)
    Final state {states[-1][1]}
    Final input {inputs[-1][1]}
    Final {end[-1][1]}
    No reported desync. Comparison covers instrumented game state, not video or sound.
    """
    if sys.stdout:print(msg)
    (run/'report.txt').write_text(msg)
    
if __name__=='__main__':compare(Path(sys.argv[1]),int(sys.argv[2]))
