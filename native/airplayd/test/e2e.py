# SPDX-License-Identifier: GPL-3.0-or-later
"""airplayd end to end on the host, as the app drives it (status.js):
control "start" -> the receiver advertises itself over mDNS and answers
AirPlay's GET /info on port 7000; "selftest" -> the bundled clip, split into
access units, goes through the pipeline into the renderer video file;
the HUD heartbeat without cluster-render -> hud "unavailable"; "stop" ->
stopped, the video file gone; SIGTERM -> status "stopped".
With APD_CR_SERVICE set to cluster-render's host service (its make
build/host/host_service: the real service over fake display backends), the
HUD heartbeat puts the picture on its hud target (800x480) instead.
Decoding is off here (--no-decode: the GPU's MSDK is the car's; each access
unit becomes a test picture); the decoder itself is in unit_test against the
fake MSDK.
python3 -I test/e2e.py <airplayd>   (the self-test clip: the one in the program)"""
import json, os, signal, socket, struct, subprocess, sys, tempfile, time

BIN = sys.argv[1]
RUN = tempfile.mkdtemp(prefix='apd-run-')
VIDEO = '/dev/shm/mgu-video-apd-e2e'
failures = []


def check(cond, what):
    print(('ok    ' if cond else 'FAIL  ') + what)
    if not cond:
        failures.append(what)


def status():
    try:
        with open(os.path.join(RUN, 'status.json')) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def wait_for(pred, timeout=10.0):
    end = time.time() + timeout
    while time.time() < end:
        s = status()
        if pred(s):
            return s
        time.sleep(0.1)
    return status()


def control(word):
    with open(os.path.join(RUN, 'control'), 'w') as f:
        f.write(word + '\n')


def iface():
    """The first interface but lo with an IPv4 address."""
    import fcntl
    for _, name in socket.if_nameindex():
        if name == 'lo':
            continue
        sk = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            fcntl.ioctl(sk.fileno(), 0x8915, struct.pack('256s', name.encode()[:15]))   # SIOCGIFADDR
            return name
        except OSError:
            pass
        finally:
            sk.close()
    return 'lo'


def mdns_query(name):
    """A PTR question for name, multicast; the answers' bytes."""
    q = struct.pack('>HHHHHH', 0, 0, 1, 0, 0, 0)
    for label in name.split('.'):
        q += bytes([len(label)]) + label.encode()
    q += b'\0' + struct.pack('>HH', 12, 1)
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(('', 0))
    s.settimeout(0.5)
    got = b''
    for _ in range(6):
        s.sendto(q, ('224.0.0.251', 5353))
        try:
            while True:
                data, _ = s.recvfrom(9000)
                got += data
        except socket.timeout:
            pass
        if got:
            break
    s.close()
    return got


def http_get(path, port=7000):
    c = socket.create_connection(('127.0.0.1', port), timeout=5)
    c.sendall(('GET %s RTSP/1.0\r\nCSeq: 1\r\nUser-Agent: AirPlay/xyz\r\n\r\n' % path).encode())
    data = b''
    try:
        while True:
            b = c.recv(65536)
            if not b:
                break
            data += b
            head, _, body = data.partition(b'\r\n\r\n')
            if b'Content-Length' in head:
                n = int([l for l in head.split(b'\r\n') if l.lower().startswith(b'content-length')][0].split(b':')[1])
                if len(body) >= n:
                    break
    except socket.timeout:
        pass
    c.close()
    return data


CR = os.environ.get('APD_CR_SERVICE')
CR_SOCK = os.path.join(RUN, 'cr.sock' if CR else 'no-cr.sock')
crp = subprocess.Popen([CR, CR_SOCK], stdin=subprocess.PIPE) if CR else None
p = subprocess.Popen([BIN, '--run-dir', RUN, '--video', VIDEO, '--iface', iface(), '--no-firewall', '--no-decode',
                      '--group', 'root', '--name', 'My Bmw AirPlay', '--cr-socket', CR_SOCK])
try:
    s = wait_for(lambda s: s.get('state') == 'stopped', 5)
    check(s.get('state') == 'stopped', 'starts stopped, waiting for the app')
    check(oct(os.stat(RUN).st_mode & 0o777) == '0o775', 'runtime folder 0775')

    control('start')
    s = wait_for(lambda s: s.get('state') == 'waiting', 10)
    check(s.get('state') == 'waiting', 'start -> waiting for an iPhone (state %s %s)' % (s.get('state'), s.get('error')))
    check(s.get('iface') == iface() and s.get('ip'), 'advertised on %s %s' % (s.get('iface'), s.get('ip')))
    check(any(i.startswith(iface()) for i in s.get('interfaces', [])), 'interfaces listed')

    ans = mdns_query('_airplay._tcp.local')
    check(b'My Bmw AirPlay' in ans, 'mDNS answers _airplay._tcp with the receiver (%d bytes)' % len(ans))
    ans = mdns_query('_raop._tcp.local')
    check(b'My Bmw AirPlay' in ans, 'mDNS answers _raop._tcp')
    check(b'features=' in ans or b'ft=' in ans, 'TXT record with the features')
    s = wait_for(lambda s: '/' in s.get('mdns', '') and not s.get('mdns', '').startswith(iface() + ' 0/'), 3)
    m = s.get('mdns', '')
    check(m.startswith(iface() + ' ') and int(m.split()[1].split('/')[1].rstrip(',')) > 0,
          'mDNS questions counted and answered on %s (%s)' % (iface(), m))
    check(isinstance(s.get('hotspot'), list) and isinstance(s.get('clients'), list),
          'hotspot and Wi-Fi clients reported (%s, %s)' % (s.get('hotspot'), s.get('clients')))

    r = http_get('/info')
    check(r.startswith(b'RTSP/1.0 200'), 'GET /info -> 200 (%r)' % r[:40])
    check(b'bplist00' in r, '/info is a binary plist')
    check(b'My Bmw AirPlay' in r, '/info names the receiver')

    control('selftest')
    s = wait_for(lambda s: s.get('state') == 'streaming' and s.get('selftest'), 10)
    check(s.get('state') == 'streaming' and s.get('selftest'), 'selftest -> streaming (%s)' % s.get('state'))
    time.sleep(2.5)
    s = status()
    check(s.get('frames', 0) >= 50, 'selftest clip pushed at ~30 a second (%s in ~3 s)' % s.get('frames'))
    check(s.get('video') == VIDEO, 'video path reported')
    check(s.get('width') == 1280 and s.get('height') == 720, 'picture size reported')
    with open(VIDEO, 'rb') as f:
        head = f.read(64)
    magic, ver, w, h, seq, slot, nslot, matrix = struct.unpack('<8I', head[:32])
    check(magic == 0x4656474d and ver == 1 and (w, h) == (1280, 720) and nslot == 3 and matrix == 1,
          'renderer video file header (%dx%d, %d slots)' % (w, h, nslot))
    shm = wait_for(lambda s: any(x.startswith('mgu-video-apd-e2e 1280x720 seq') for x in s.get('shm', [])), 3).get('shm', [])
    check(any(x.startswith('mgu-video-apd-e2e 1280x720 seq') for x in shm), '/dev/shm videos listed (%s)' % shm)
    check(seq >= 50 and os.path.getsize(VIDEO) == 64 + 3 * 1280 * 720 * 3 // 2, 'frames written (seq %d)' % seq)

    with open(os.path.join(RUN, 'hud'), 'w') as f:
        f.write('on %d\n' % int(time.time() * 1000))
    s = wait_for(lambda s: s.get('hud', {}).get('state') in ('starting', 'on', 'unavailable'), 3)
    check(s['hud']['state'] in ('starting', 'on', 'unavailable'), 'HUD heartbeat -> the HUD client starts (%s)' % s['hud'])
    end = time.time() + 7
    while time.time() < end:
        # the HUD zoomed and moved, and the instrument cluster too (cluster-render's "map")
        for name, extra in (('hud', ' zoom=150 dx=0 dy=-10'), ('cluster', ' zoom=100 dx=5 dy=0')):
            with open(os.path.join(RUN, name), 'w') as f:
                f.write('on %d%s\n' % (int(time.time() * 1000), extra))
        time.sleep(0.4)
    s = status()
    if CR:
        check(s['hud']['state'] == 'on' and s['hud']['size'] == '800x480', 'HUD on, 800x480 (%s)' % s['hud'])
        check(s['hud']['fps'] >= 5, 'HUD fed at its rate (%s fps)' % s['hud']['fps'])
        check(s['cluster']['state'] == 'on' and s['cluster']['size'] == '1088x480', 'cluster on, 1088x480 (%s)' % s['cluster'])
    else:
        check(s['hud']['state'] == 'unavailable' and 'cluster-render' in s['hud'].get('error', ''),
              'no cluster-render -> HUD unavailable (%s)' % s['hud'])
        check(s['cluster']['state'] == 'unavailable' and 'cluster-render' in s['cluster'].get('error', ''),
              'no cluster-render -> cluster unavailable (%s)' % s['cluster'])
    time.sleep(2)   # heartbeat stopped: off after 1.5 s
    s = status()
    check(s['hud']['state'] == 'off', 'no heartbeat for 2 s -> HUD off (%s)' % s['hud'])
    check(s['cluster']['state'] == 'off', 'no heartbeat for 2 s -> cluster off (%s)' % s['cluster'])

    control('stop')
    s = wait_for(lambda s: s.get('state') == 'stopped', 5)
    check(s.get('state') == 'stopped', 'stop -> stopped')
    check(not os.path.exists(VIDEO), 'video file removed at stop')
    try:
        http_get('/info')
        check(False, 'port 7000 closed after stop')
    except OSError:
        check(True, 'port 7000 closed after stop')

    control('start')
    s = wait_for(lambda s: s.get('state') == 'waiting', 10)
    check(s.get('state') == 'waiting', 'start again -> waiting (same ports reused)')
    check(s.get('ports') == 'tcp 7000,7100 udp 6000,6001,7011', 'standard ports (%s)' % s.get('ports'))
    check(any(l.startswith('state ') for l in s.get('log', [])), 'newest log lines in the status (%r)' % s.get('log', [])[-3:])

    # another AirPlay stack (the head unit's CarPlay) on 7000 and 6000: the next free block
    control('stop')
    wait_for(lambda s: s.get('state') == 'stopped', 5)
    squat_t = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    squat_t.bind(('', 7000))
    squat_t.listen(1)
    squat_u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    squat_u.bind(('', 6000))
    control('start')
    s = wait_for(lambda s: s.get('state') == 'waiting', 10)
    check(s.get('state') == 'waiting', '7000 taken -> still waiting (%s %s %s)' % (s.get('state'), s.get('error'), s.get('detail')))
    check(s.get('ports') == 'tcp 47000,47100 udp 46000,46001,47011', 'moved to the next ports (%s)' % s.get('ports'))
    busy = ' | '.join(s.get('busy', []))
    check('tcp 7000 python' in busy and 'udp 6000 python' in busy, 'who holds them is reported (%s)' % busy)
    ans = mdns_query('_airplay._tcp.local')
    check(struct.pack('>H', 47000) in ans, 'mDNS advertises port 47000')
    r = http_get('/info', 47000)
    check(r.startswith(b'RTSP/1.0 200'), 'GET /info on 47000 -> 200')
    squat_t.close()
    squat_u.close()
finally:
    p.send_signal(signal.SIGTERM)
    try:
        rc = p.wait(10)
    except subprocess.TimeoutExpired:
        p.kill()
        rc = None
if crp:
    crp.kill()
check(rc == 0, 'SIGTERM -> exit 0 (%s)' % rc)
check(status().get('state') == 'stopped', 'status stopped after exit')
print('e2e: %s' % ('%d failure(s)' % len(failures) if failures else 'ok'))
sys.exit(1 if failures else 0)
