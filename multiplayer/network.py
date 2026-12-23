from pathlib import Path
import ipaddress,socket,select,secrets,time,threading,os,subprocess,hashlib,json
import sys
package=Path(sys.executable).resolve().parent if getattr(sys,'frozen',False) else Path(__file__).resolve().parents[1]
root=package/'Beta'
exe=root/'HOTD4_Recomp/hotd4-desktop.exe'
elf=root/'game/disk0/elf/hod4M.elf'
PORT=40998
MAGIC=b'HOTD4-1.3.44-MP04'
defaults=dict(device='Mouse',style='Original Red',width=50,offsetX=0,offsetY=0,scaleX=100,scaleY=100,shake=True,grenade='Middle',window='1280x720',aa=0,af=0)
styles=['Original Red','Blue Circle','Red Square','Name Entry']
devices=['Mouse','Sinden','Gun4IR','Raw mouse','Raw lightgun']
class LobbyError(Exception):pass
def version():
 if hashlib.sha256(elf.read_bytes()).hexdigest()!='72fdd45830acd9317ec1e4f97de35a270c94746068fdaf827381c91bb47aa296':raise LobbyError('HOTD 4 Rev A files required')
 record=json.loads((exe.parents[1]/'local-build.json').read_text())
 if hashlib.sha256(exe.read_bytes()).hexdigest()!=record['executable_sha256']:
  raise LobbyError('Local build changed. Run Setup.cmd again.')
 # Local PE timestamps and build paths differ between PCs.
 digest=hashlib.sha256((package/'package-manifest.json').read_bytes()).hexdigest()
 if digest!=record['package_manifest_sha256']:raise LobbyError('Run Setup.cmd for this beta.')
 return MAGIC+b'-'+digest.encode()
def private(ip):
 a=ipaddress.IPv4Address(ip)
 return any(a in ipaddress.ip_network(n) for n in ['127.0.0.0/8','192.168.0.0/16','10.0.0.0/8','172.16.0.0/12','169.254.0.0/16'])
def discover(stop,dest='255.255.255.255'):
 with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as u:
  u.setsockopt(socket.SOL_SOCKET,socket.SO_BROADCAST,1)
  u.settimeout(.18)
  found=set()
  for i in range(10):
   if stop.is_set():break
   if i%4==0:u.sendto(MAGIC,(dest,PORT))
   try:
    data,(ip,port)=u.recvfrom(1024)
    if port==PORT and private(ip) and data==MAGIC+b' HOST':found.add(ip)
   except (TimeoutError,ConnectionResetError):pass
  return sorted(found)
def line(s):
 data=b''
 while len(data)<160:
  c=s.recv(1)
  if not c:raise LobbyError('Peer disconnected')
  if c==b'\n':return data
  data+=c
 raise LobbyError('Bad lobby message')
def send(s,data):s.sendall(data+b'\n')
def host(code,ver,stop,status,bind=''):
 with socket.socket() as t,socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as u:
  t.bind((bind,PORT));t.listen(3);u.bind((bind,PORT))
  status('Hosting  •  PIN '+code+'  •  Waiting for P2')
  while not stop.is_set():
   for sock in select.select([t,u],[],[],.2)[0]:
    if sock==u:
     try:
      data,addr=u.recvfrom(1024)
      if data==MAGIC and private(addr[0]):u.sendto(MAGIC+b' HOST',addr)
     except OSError:pass
     continue
    c,addr=t.accept()
    try:
     if not private(addr[0]):raise LobbyError()
     c.settimeout(4)
     request=line(c)
     if request!=ver+b' '+code.encode():
      send(c,b'Wrong PIN' if request.startswith(ver+b' ') else b'Version mismatch')
      stop.wait(.35);raise LobbyError()
     sid=secrets.randbelow(0xfffffffe)+1
     send(c,b'READY '+str(sid).encode())
     if line(c)!=b'OK':raise LobbyError()
     send(c,b'GO')
     return c,sid
    except (OSError,LobbyError):c.close()
 raise LobbyError('Stopped')
def join(ip,code,ver):
 if not private(ip):raise LobbyError('Enter a private LAN IPv4 address')
 s=socket.create_connection((ip,PORT),4)
 try:
  send(s,ver+b' '+code.encode())
  msg=line(s)
  if not msg.startswith(b'READY '):raise LobbyError(msg.decode('ascii','replace')[:40])
  sid=int(msg.split()[1])
  if not 0<sid<2**32:raise LobbyError('Invalid session')
  send(s,b'OK')
  if line(s)!=b'GO':raise LobbyError('Start cancelled')
  return s,sid
 except BaseException:s.close();raise
def launch(seat,sid,peer,opt,qa=0,fault=False,online=False):
 p=root/'runs'/str(sid)/('P'+str(seat))
 p.mkdir(parents=True,exist_ok=False)
 device=opt['device']
 mode=0 if device=='Mouse' else 2
 ini=p/'lindbergh.ini'
 full=opt['window']=='Fullscreen' and not qa
 ini.write_text(f"width = 1360\nheight = 768\nfullscreen = {int(full)}\nraw_mouse = 0\nmouse_grab = 0\ncrosshair = 1\naa = {opt['aa']}\naf = {opt['af']}\nmuted = {int(bool(qa))}\n")
 for name,v in {'input-profile':mode,'sinden-profile':int(device=='Sinden'),'sinden-width':opt['width'],'crosshair-profile':styles.index(opt['style']),'aa-profile':opt['aa']}.items():
  (p/(name+'.txt')).write_text(str(v))
 (p/'options.json').write_text(json.dumps(opt,indent=2))
 env={k:v for k,v in os.environ.items() if not k.startswith(('LINDBERGH_','TEA_','HOTD4_','H4_','SDL_'))}
 cal=[opt[k] for k in ('offsetX','offsetY','scaleX','scaleY')]+[int(opt['shake']),{'Middle':2,'Mouse 4':4,'Mouse 5':5}[opt['grenade']]]
 env.update(TEA_DIR=str(elf.parent),HOTD4_SETTINGS_DIR=str(p),HOTD4_CROSSHAIR_PROFILE=str(p/'crosshair-profile.txt'),LINDBERGH_SETTINGS_FILE=str(ini),LINDBERGH_NVRAM=str(p/'nvram.bin'),LINDBERGH_WIDTH='1360',LINDBERGH_HEIGHT='768',LINDBERGH_DIPSW='E0',LINDBERGH_HOTD4_PACE_CUTSCENES='1',LINDBERGH_FULLSCREEN=str(int(full)),HOTD4_PAUSE_MENU='0',HOTD4_COOP_DEMO=f'{seat}:{sid}',H4_PEER=peer,H4_CAL=','.join(map(str,cal)))
 if online:env["H4_ONLINE"]="1"
 if not full:env['LINDBERGH_WINDOW']=opt['window']
 if device=='Raw mouse':env['H4_REL']='1'
 if qa:env.update(ALSOFT_DRIVERS='null',SDL_AUDIODRIVER='dummy',SDL_AUDIO_DRIVER='dummy',LINDBERGH_HIDDEN='1',LINDBERGH_EXIT_AFTER=str(qa+3800),HOTD4_COOP_STOP=str(qa),HOTD4_COOP_QA='1')
 if fault:env['H4_FAULT']='1'
 with (p/'game.log').open('wb') as log:
  return subprocess.Popen([exe,elf],env=env,cwd=p,creationflags=subprocess.CREATE_NO_WINDOW,stdout=log,stderr=log)
def play(s,sid,seat,opt,stop,status,qa=0,fault=False,online=False):
 peer=s.getpeername()[0]
 s.settimeout(3)
 s.setsockopt(socket.IPPROTO_TCP,socket.TCP_NODELAY,1)
 proc=launch(seat,sid,peer,opt,qa,fault)
 status(f'P{seat} • {peer} • Starting • PID {proc.pid}')
 start=last=time.monotonic()
 next_ping=0
 ping='...'
 try:
  while not stop.is_set():
   if qa and time.monotonic()-start>540:raise LobbyError("QA timeout")
   if proc.poll() is not None:
    send(s,b'EXIT '+str(proc.returncode).encode())
    return proc.returncode
   now=time.monotonic()
   if now-last>8:raise LobbyError('Peer timed out')
   if now>=next_ping:
    send(s,b'PING '+str(time.monotonic_ns()).encode())
    next_ping=now+1
   if select.select([s],[],[],.1)[0]:
    msg=line(s)
    last=time.monotonic()
    if msg.startswith(b'PING '):send(s,b'PONG '+msg[5:])
    elif msg.startswith(b'PONG '):
     ping=round((time.monotonic_ns()-int(msg[5:]))/1e6,1)
     status(f'Connected • P{seat} • {peer} • {ping} ms • {int(now-start)} s')
    elif msg.startswith(b'EXIT '):
     try:return proc.wait(timeout=4 if qa else .5)
     except subprocess.TimeoutExpired:raise LobbyError('Peer left • code '+msg[5:].decode())
    else:raise LobbyError('Invalid packet')
  raise LobbyError('Stopped')
 finally:
  if proc.poll()==None:proc.terminate()
  proc.wait()


