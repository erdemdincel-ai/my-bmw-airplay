# SPDX-License-Identifier: GPL-3.0-or-later
"""python3 -I test/e2e_multi.py BIN - the receiver advertised on two networks at once
(the car's hotspot and the Wi-Fi it is a client of): run in a container with two
interfaces (make test-multi). A question asked on each network gets the receiver's
address on that network."""
import json, os, socket, struct, subprocess, sys, tempfile, time, fcntl

BIN = sys.argv[1]
RUN = tempfile.mkdtemp(prefix='apd-multi-')
fails = 0


def check(c, what):
    global fails
    print(('ok    ' if c else 'FAIL  ') + what)
    fails += 0 if c else 1


def addr_of(name):
    sk = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        return socket.inet_ntoa(fcntl.ioctl(sk.fileno(), 0x8915, struct.pack('256s', name.encode()[:15]))[20:24])
    except OSError:
        return None
    finally:
        sk.close()


ifs = [n for _, n in socket.if_nameindex() if n != 'lo' and addr_of(n)]
if len(ifs) < 2:
    print('e2e_multi: needs two interfaces with IPv4 (have %s)' % ifs)
    sys.exit(2)
ifs = ifs[:2]


def status():
    try:
        with open(os.path.join(RUN, 'status.json')) as f:
            return json.load(f)
    except Exception:
        return {}


def a_records(data):
    """IPv4 addresses of the A records in an mDNS answer (rough parse: type 1, class 0x8001, len 4)."""
    out = set()
    i = 0
    while True:
        i = data.find(b'\x00\x01\x80\x01', i)
        if i < 0:
            return out
        if i + 14 <= len(data) and data[i + 8:i + 10] == b'\x00\x04':
            out.add(socket.inet_ntoa(data[i + 10:i + 14]))
        i += 1


def ask(local):
    q = struct.pack('>HHHHHH', 0, 0, 1, 0, 0, 0)
    for label in '_airplay._tcp.local'.split('.'):
        q += bytes([len(label)]) + label.encode()
    q += b'\0' + struct.pack('>HH', 12, 0x8001)   # QU: answer me by unicast too
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(local))
    s.bind((local, 0))
    s.settimeout(0.5)
    got = b''
    for _ in range(6):
        s.sendto(q, ('224.0.0.251', 5353))
        try:
            while True:
                got += s.recvfrom(9000)[0]
        except socket.timeout:
            pass
        if got:
            break
    s.close()
    return got


p = subprocess.Popen([BIN, '--run-dir', RUN, '--video', '/dev/shm/mgu-video-apd-multi', '--iface', ','.join(ifs),
                      '--no-firewall', '--no-decode', '--group', 'root', '--start'])
try:
    end = time.time() + 10
    while time.time() < end and status().get('state') != 'waiting':
        time.sleep(0.1)
    st = status()
    ips = [addr_of(n) for n in ifs]
    check(st.get('iface') == ','.join(ifs) and st.get('ip') == ','.join(ips),
          'advertised on both (%s %s)' % (st.get('iface'), st.get('ip')))
    for n, ip in zip(ifs, ips):
        got = a_records(ask(ip))
        check(got == {ip}, 'a question on %s gets its address %s (got %s)' % (n, ip, sorted(got)))
    time.sleep(1.5)
    m = status().get('mdns', '')
    check(all((n + ' ') in m for n in ifs), 'questions counted on each (%s)' % m)
finally:
    p.terminate()
    p.wait(5)

# advertised on the first only: a question from the other network (the iPhone on an
# interface airplayd did not name) is still answered, with that network's address
p = subprocess.Popen([BIN, '--run-dir', RUN, '--video', '/dev/shm/mgu-video-apd-multi', '--iface', ifs[0],
                      '--no-firewall', '--no-decode', '--group', 'root', '--start'])
try:
    end = time.time() + 10
    while time.time() < end and status().get('state') != 'waiting':
        time.sleep(0.1)
    ips = [addr_of(n) for n in ifs]
    got = a_records(ask(ips[1]))
    check(got == {ips[1]}, 'a question on %s, not advertised there, still answered with %s (got %s)' % (ifs[1], ips[1], sorted(got)))
    got = a_records(ask(ips[0]))
    check(got == {ips[0]}, 'and on %s with %s (got %s)' % (ifs[0], ips[0], sorted(got)))
finally:
    p.terminate()
    p.wait(5)
print('e2e_multi: ' + ('ok' if not fails else '%d failure(s)' % fails))
sys.exit(1 if fails else 0)
