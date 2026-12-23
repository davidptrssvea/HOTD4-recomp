"""One invitation, one authenticated Iroh connection, one local game."""
import asyncio as aio
import base64, re, secrets, socket, time
import iroh
import network as n

ALPN = b'hotd4/online/3'
PREFIX = 'H4-3-'
SUFFIX = '.relay.n0.iroh.link'
LOCAL = '127.0.0.1'

def invite(endpoint, guest):
    relay = endpoint.addr().relay_url()
    if not relay or not re.fullmatch(r'https://[a-z0-9-]{1,63}'+re.escape(SUFFIX)+r'\.?/', relay):
        raise n.LobbyError('No supported relay available. Please retry.')
    raw = endpoint.id().to_bytes() + guest.to_bytes() + relay.split('/')[2].split('.')[0].encode()
    return PREFIX + base64.urlsafe_b64encode(raw).decode().rstrip('=')

def parse(code):
    bad = n.LobbyError('Paste the complete H4-3- invite from your friend.')
    if not re.fullmatch(r'H4-3-[a-zA-Z0-9_-]{87,170}', code):
        raise bad
    try:
        raw = base64.urlsafe_b64decode(code[len(PREFIX):]+'===')
        if not re.fullmatch(rb'[a-z0-9-]{1,63}',raw[64:]):
            raise bad
        relay = 'https://' + raw[64:].decode() + SUFFIX + './'
        addr = iroh.EndpointAddr(iroh.EndpointId.from_bytes(raw[:32]),relay,[])
        return addr, raw[32:64]
    except Exception:
        raise bad from None

async def connect(ep, guest, addr):
    if addr:
        return await ep.connect(addr, ALPN)
    while True:
        incoming = await ep.accept_next()
        if not incoming:
            raise n.LobbyError('Room closed')
        try:
            async with aio.timeout(6):
                conn = await (await incoming.accept()).connect()
            if conn.remote_id().to_bytes() == guest.public().to_bytes():
                return conn
            conn.close(1,b'Private room')
        except (iroh.IrohError, TimeoutError):
            continue

async def handshake(conn, host, version):
    if host:
        stream = await conn.accept_bi()
        if await stream.recv().read_exact(len(version)) != version:
            await stream.send().write_all(b'\0'*4)
            await aio.sleep(.5)
            raise n.LobbyError('Version mismatch. Use the same beta on both PCs.')
        sid = secrets.randbelow(0xfffffffe)+1
        await stream.send().write_all(sid.to_bytes(4,'little'))
        if await stream.recv().read_exact(1) != b'Y':
            raise n.LobbyError('Join cancelled')
    else:
        stream = await conn.open_bi()
        await stream.send().write_all(version)
        sid = int.from_bytes(await stream.recv().read_exact(4),'little')
        if not sid:
            raise n.LobbyError('Version mismatch. Use the same beta on both PCs.')
        await stream.send().write_all(b'Y')
    return sid,stream

async def bridge(conn, udp, target, header, outgoing):
    loop = aio.get_running_loop()
    while True:
        if outgoing:
            try:
                data, source = await loop.sock_recvfrom(udp,2048)
            except ConnectionResetError:
                continue
            if source != target:
                continue
        else:
            data = await conn.read_datagram()
        if not (8 <= len(data) <= 116 and data.startswith(header)):
            continue
        if outgoing:
            conn.send_datagram(data)
        else:
            await loop.sock_sendto(udp,data,target)

async def game(conn, stream, sid, seat, opt, status, qa):
    base = 40996 if seat == 1 else 41006
    target = (LOCAL,base+seat-1)
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as udp:
        udp.setblocking(False)
        udp.bind((LOCAL,base+2-seat))

        proc = n.launch(seat,sid,LOCAL,opt,qa,online=True)
        header = b'H4L7'+sid.to_bytes(4,'little')
        tasks = [aio.create_task(bridge(conn,udp,target,header,d)) for d in (True,False)]
        last = 0
        try:
            while proc.poll() is None:
                if time.monotonic()-last >= 1:
                    last = time.monotonic()
                    route = next(('Relay' if p.is_relay else 'Direct' for p in conn.paths() if p.is_selected),'Connecting')
                    status(f'P{seat}  •  {route}  •  {conn.rtt()} ms  •  Session {sid}')
                finished,_ = await aio.wait(tasks,timeout=.1,return_when=aio.FIRST_COMPLETED)
                if finished:
                    for _ in range(40 if qa else 6):
                        if proc.poll() is not None:
                            break
                        await aio.sleep(.1)
                    if proc.poll() is None:
                        raise n.LobbyError('Friend disconnected. Create a new invite to reconnect.')
            return proc.returncode
        finally:
            for task in tasks:
                task.cancel()
            await aio.gather(*tasks,return_exceptions=True)
            if proc.poll() is None:
                proc.terminate()
            proc.wait()

async def session(code, opt, status, version, qa=0):
    addr,key = parse(code) if code else (None,None)
    builder = iroh.EndpointBuilder()
    builder.apply_minimal()
    builder.relay_mode(iroh.RelayMode.default_mode())
    builder.alpns([ALPN])
    if key:
        builder.secret_key(key)
    guest = iroh.SecretKey.generate() if not addr else None
    status('Connecting to the Internet…')
    ep = await aio.wait_for(builder.bind(),10)
    try:
        await aio.wait_for(ep.online(),20)
        if not addr:
            status(('invite',invite(ep,guest)))
        else:
            status('Joining room…')
        conn = await aio.wait_for(connect(ep,guest,addr),30 if addr else 600)
        try:
            status('Checking game versions…')
            sid,stream = await aio.wait_for(handshake(conn,not addr,version),15)
            status(('connected',sid))
            return sid,await game(conn,stream,sid,2 if addr else 1,opt,status,qa)
        finally:
            conn.close(0,b'End')
    finally:
        await aio.wait_for(ep.close(),5)

async def run(code,opt,status,version,stop,qa=0):
    task = aio.create_task(session(code,opt,status,version,qa))
    try:
        while not task.done():
            if stop.is_set():
                task.cancel()
                await aio.gather(task,return_exceptions=True)
                raise n.LobbyError('Stopped')
            await aio.wait([task], timeout=.1)
        return task.result()
    except TimeoutError:
        raise n.LobbyError('Timed out. Check Internet access and request a new invite.') from None
    except iroh.IrohError:
        raise n.LobbyError('Connection failed. Ask your friend for a fresh invite.') from None

