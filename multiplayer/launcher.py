from network import *
import tkinter as tk
from tkinter import ttk
from queue import SimpleQueue
import sys, asyncio, internet, network
from tkinter import filedialog
ui=tk.Tk()
ui.withdraw()
ui.title('HOTD 4   /   Network Co-op   •   v1.3.44 • Online Beta 03')
ui.configure(bg='#10161d')
ui.resizable(False,False)
theme=ttk.Style()
theme.theme_use('clam')
theme.configure('.',font=('Segoe UI',10))
theme.configure('TButton',background='#223548',foreground='white',borderwidth=0,padding=9)
theme.map('TButton',background=[('active','#39536a')],foreground=[('disabled','#728395')])
theme.configure('Accent.TButton',background='#9c2735')
theme.map('Accent.TButton',background=[('active','#bc3548')])
def label(parent,text,row,col,span=1,color='#ccd7e2',font=('Segoe UI',10)):
 w=tk.Label(parent,text=text,fg=color,bg=parent['bg'],font=font,anchor='w')
 w.grid(row=row,column=col,columnspan=span,sticky='ew',padx=9,pady=4)
 return w
def block(color):
 f=tk.Frame(ui,bg=color,padx=10,pady=8)
 f.pack(fill='x',padx=14,pady=4)
 return f
head=block('#10161d')
label(head,'HOTD 4    /    NETWORK CO-OP',0,0,1,'white',('Segoe UI',17,'bold'))
label(head,'REV. A      •      1.3.44     /     ONLINE BETA 03',1,0,1,'#ff7783')
pages=ttk.Notebook(ui)
pages.pack(fill='x',padx=14,pady=4)
def page(name):
 f=tk.Frame(pages,bg='#192633',padx=10,pady=8)
 pages.add(f,text='   '+name+'   ')
 return f
web=page('Internet')
net=page('Local network')
label(net,'Host IPv4',0,0)
ip=ttk.Combobox(net,width=18)
ip.grid(row=0,column=1,padx=4)
label(net,'Join PIN',0,2)
pin=ttk.Entry(net,width=10)
pin.grid(row=0,column=3,padx=6)
def button(f,text,r,c,fn,accent=False):
 b=ttk.Button(f,text=text,command=fn,style='Accent.TButton' if accent else 'TButton')
 b.grid(row=r,column=c,padx=5,pady=7,sticky='ew')
 return b
buttons=[button(net,'Host Game',1,0,lambda:start('host'),True),button(net,'Join Game',1,1,lambda:start('join')),button(net,'Find LAN',1,2,lambda:start('scan'))]
def copy_invite():
 try:
  ui.clipboard_clear()
  ui.clipboard_append(invitation.get())
  status.config(text='Invite copied • send it privately to your friend')
 except tk.TclError:status.config(text='Clipboard busy • copy the invite manually')
def paste_join():
 try:code=ui.clipboard_get().strip()
 except tk.TclError:code=''
 if invitation.get().strip():code=invitation.get().strip()
 start('guest',code)
invitation=tk.StringVar()
label(web,'Send an invite privately. Direct connections may reveal your IP to your friend.',0,0,3,'#b7cee3',('Segoe UI',9))
buttons.extend([button(web,'Host Online',1,0,lambda:start('room'),True),button(web,'Paste & Join',1,2,paste_join,True)])
copy=button(web,'Copy Invite',1,1,copy_invite)
copy.state(['disabled'])
entry=ttk.Entry(web,textvariable=invitation,width=42)
entry.grid(row=2,column=0,columnspan=3,padx=5,sticky='ew')
web.columnconfigure((0,1,2),weight=1)
cancel=button(foot_holder:=block('#10161d'),'Stop',0,1,lambda:stop.set())
foot_holder.columnconfigure(0,weight=1)
cancel.state(['disabled'])
try:addresses=', '.join(a for a in socket.gethostbyname_ex(socket.gethostname())[2] if private(a))
except OSError:addresses=''
label(net,'This PC    '+(addresses or 'Use your LAN address'),2,0,4,'#98b3ca')
prefs=block('#192633')
path=root/'local-settings.json'
saved=defaults.copy()
try:saved.update(json.loads(path.read_text()))
except (OSError,ValueError,TypeError):pass
fields={}
def field(key,name,i,options=None,limits=None):
 row,col=i//2,(i%2)*2
 label(prefs,name,row,col)
 if options:w=ttk.Combobox(prefs,values=options,width=16,state='readonly')
 else:w=ttk.Spinbox(prefs,from_=limits[0],to=limits[1],width=16)
 w.set(str(saved[key]))
 w.grid(row=row,column=col+1,padx=4,pady=3)
 fields[key]=(w,options,limits)
field('device','Local input',0,devices)
field('style','Crosshair',1,styles)
field('grenade','Grenade',2,['Middle','Mouse 4','Mouse 5'])
field('width','Sinden border %',3,[25,50,75,100])
field('offsetX','X offset',4,limits=(-320,320))
field('offsetY','Y offset',5,limits=(-240,240))
field('scaleX','X scale %',6,limits=(50,150))
field('scaleY','Y scale %',7,limits=(50,150))
field('window','Display',8,['850x480','1020x576','1280x720','1360x768','1920x1080','Fullscreen'])
field('aa','Anti-aliasing',9,[0,2,4,8])
field('af','Anisotropy',10,[0,2,4,8,16])
shake=tk.BooleanVar(value=saved['shake'])
tk.Checkbutton(prefs,text='Shake to reload / escape',variable=shake,bg='#192633',fg='white',selectcolor='#10161d',activebackground='#192633',activeforeground='white').grid(row=5,column=2,columnspan=2)
label(prefs,'Left  Fire      Right  Reload      G  Grenade      Enter  Start      C  Coin',6,0,4,'#98b3ca')
status=label(foot_holder,'Host a game or copy a friend’s invite and click Paste & Join.',0,0,1,'#55e4bf',('Segoe UI',10,'bold'))
status.configure(wraplength=400)
def options():
 opt={'shake':shake.get()}
 for k,(w,choices,span) in fields.items():
  value=w.get()
  if isinstance(defaults[k],int):value=int(value)
  if (choices and value not in choices) or (span and not span[0]<=value<=span[1]):raise ValueError('Check '+k)
  opt[k]=value
 return opt
events=SimpleQueue()
stop=threading.Event()
busy=closing=False
def worker(mode,addr,code,opt):
 try:
  if mode=='scan':
   events.put(discover(stop));return
  ver=version()
  if mode in ('room','guest'):
   sid,rc=asyncio.run(internet.run(code,opt,events.put,ver,stop))
  else:
   if mode=='host':s,sid=host(code,ver,stop,events.put)
   else:s,sid=join(addr,code,ver)
   with s:rc=play(s,sid,1 if mode=='host' else 2,opt,stop,events.put)
  events.put({0:'Game closed',71:'Game port in use',72:'Gameplay connection lost',74:'Sync mismatch • session stopped'}.get(rc,f'Game error {rc} • see runs/{sid}'))
 except Exception as e:events.put(str(e))
 finally:events.put(None)
def start(mode,invite=''):
 global busy
 if busy:return
 try:
  opt=options()
  code=pin.get().strip() if mode=='join' else f'{secrets.randbelow(1000000):06d}'
  if len(code)!=6 or not code.isascii() or not code.isdigit():raise ValueError('Enter the six-digit host PIN')
  if mode=='join' and not private(ip.get().strip()):raise ValueError('Enter host LAN address')
  if mode in ('room','guest'):
   code=invite
   if mode=='guest':internet.parse(code)
  if not exe.is_file() or not elf.is_file():raise ValueError('Run Setup.cmd in the beta folder first.')
  path.write_text(json.dumps(opt,indent=2))
 except Exception as e:status.config(text=str(e));return
 invitation.set('')
 entry.configure(state='readonly')
 busy=True
 stop.clear()
 for b in buttons:b.state(['disabled'])
 cancel.state(['!disabled'])
 status.config(text='Searching…' if mode=='scan' else 'Preparing game…')
 threading.Thread(target=worker,args=(mode,ip.get().strip(),code,opt)).start()
def close():
 global closing
 closing=True
 stop.set()
 if not busy:ui.destroy()
def tick():
 global busy
 while not events.empty():
  item=events.get()
  if item is None:
   invitation.set('')
   entry.configure(state='normal')
   copy.state(['disabled'])
   busy=False
   if closing:ui.destroy();return
   if stop.is_set():status.config(text='Stopped')
   for b in buttons:b.state(['!disabled'])
   cancel.state(['disabled'])
  elif isinstance(item,tuple):
   if item[0]=='invite':
    invitation.set(item[1])
    copy.state(['!disabled'])
    status.config(text='Room ready • click Copy Invite • valid for 10 minutes')
   else:
    invitation.set('')
    copy.state(['disabled'])
    status.config(text='Connected • starting the game…')
  elif isinstance(item,list):
   ip.configure(values=item)
   if item:ip.set(item[0])
   status.config(text=f'{len(item)} host(s) found • enter PIN' if item else 'No hosts found • try manual IPv4')
  else:status.config(text=item)
 ui.after(100,tick)
ui.protocol('WM_DELETE_WINDOW',close)
if '--sync-test' in sys.argv:
 ui.destroy()
 from diagnostic import check_pair
 asyncio.run(check_pair())
elif '--self-test' in sys.argv:
 ui.update_idletasks()
 assert options()['device'] in devices
 assert network.version() and internet.iroh.SecretKey.generate()
 ui.destroy()
elif '--check' in sys.argv:
 ui.update_idletasks()
 print(options(),ui.winfo_reqwidth(),ui.winfo_reqheight())
 ui.destroy()
elif not exe.is_file() or not elf.is_file():
 from tkinter import messagebox
 messagebox.showinfo('HOTD4 Online • first run','Run Setup.cmd in the extracted beta folder and select your existing HOTD4-PC folder or Rev. A disk0.')
 ui.destroy()
else:
 ui.deiconify()
 tick()
 ui.mainloop()
