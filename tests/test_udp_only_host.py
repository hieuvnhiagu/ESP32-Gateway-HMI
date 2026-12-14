"""Actual B57.6 Core, Linux loopback broadcast and mock UDP peers.
I2C uses a link-time fake kernel device, no actual hardware. Test-only interface=lo.
"""
import json,socket,subprocess,threading,time,os,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]; CORE=ROOT/'AOSP/esp32_gateway'
TOKEN='labtest51-local-only'
def crc(p):
 c=65535
 for b in p:
  c^=b
  for _ in range(8):c=(c>>1)^0xA001 if c&1 else c>>1
 return c

def frame(kind,nonce):
 b=b'GD\x01'+bytes([kind])+nonce
 return b+crc(b).to_bytes(2,'big')
class Peer:
 def __init__(self,ip,cap,ident):self.ip=ip;self.cap=cap;self.ident=ident;self.active=True;self.data=bytearray();self.received=[];self.cache={};self.session=None;self.mask=set();self.guard=0;self.guardseq=None
 def desc(self):
  b=bytearray(40);id=self.ident.encode();name=b'Net-Test';b[:9]=bytes([3,16,1,7,1,self.cap,0,len(id),len(name)]);b[9:9+len(id)]=id;b[21:21+len(name)]=name;b[38:]=crc(b[:38]).to_bytes(2,'big');return b
 def handle(self,q):
  if not self.active:return b''
  a,n,x,y=q
  if a==1:
   self.guard=0;self.session=None;return bytes([0x81,n])+self.desc()[38:40]
  if a==2:return bytes([0x82,n])+self.desc()[x*2:x*2+2]
  if 0x40<=a<0x46:
   j=a-0x40
   if j==0:
    self.guard=0;self.guardseq=n;self.session=None
    if getattr(self,'swap_on_bind',None):self.ident=self.swap_on_bind;self.swap_on_bind=None
   if self.guard!=j or self.guardseq!=n or self.ident.encode().ljust(12,b'\0')[j*2:j*2+2]!=bytes([x,y]):self.guard=0;return bytes([0xEE,n,a,0])
   self.guard+=1;return bytes([a|128,n,x,y])
  if a==0x10:
   if self.guard!=6 or self.guardseq!=n:return bytes([0xEE,n,a,0])
   self.guard=0;self.session=n;self.data=bytearray(x);self.mask=set()
  elif self.session==n and 0x20<=a<0x28:
   i=2*(a-0x20);self.data[i:i+2]=bytes([x,y])[:len(self.data)-i];self.mask.add(i)
  elif self.session==n and a==0x30 and crc(self.data)==(x<<8|y) and len(self.mask)==(len(self.data)+1)//2:self.received.append(bytes(self.data));self.session=None
  else:return bytes([0xEE,n,a,0])
  return bytes([a|128,n,x,y])
 def udp(self):
  with socket.socket(type=socket.SOCK_DGRAM) as s:
   s.bind((self.ip,5001))
   while True:
    q,a=s.recvfrom(64)
    if not self.active or len(q)!=24 or q[:3]!=b'EU\x02':continue
    key=q[4:20]
    if q[3]==2:r=self.cache.get(key,q[:3]+bytes([4])+q[4:])
    elif q[3]==1:
     if key not in self.cache:
      r=self.handle(q[20:]);self.cache[key]=q[:3]+bytes([3])+key+r
     r=self.cache[key]
    else:continue
    s.sendto(r,a)

ips=['127.0.0.2','127.0.0.3']; peers={ip:Peer(ip,16,'NET_A' if i==0 else 'NET_B') for i,ip in enumerate(ips)}
for u in peers.values():threading.Thread(target=u.udp,daemon=True).start()
mode={'ips':ips.copy(),'valid':False}; seen=[]
# Broadcast listener plus specific source address sockets. Responses use service port 5002.
def discovery():
 s=socket.socket(type=socket.SOCK_DGRAM);s.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1);s.bind(('',5002));outs={}
 for ip in ips:
  o=socket.socket(type=socket.SOCK_DGRAM);o.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1);o.bind((ip,5002));outs[ip]=o
 while True:
  b,a=s.recvfrom(64)
  if len(b)!=14 or b[:4]!=b'GD\x01\x01' or crc(b[:12])!=int.from_bytes(b[12:],'big'):continue
  seen.append(b);nonce=b[4:12]
  for ip in list(mode['ips']):
   o=outs[ip];o.sendto(frame(2,bytes([nonce[0]^1])+nonce[1:]),a)
   bad=bytearray(frame(2,nonce));bad[-1]^=1;o.sendto(bad,a)
   if mode['valid']:o.sendto(frame(2,nonce),a)
threading.Thread(target=discovery,daemon=True).start()

def check(label,cond):assert cond,label;print('PASS',label,flush=True)
with tempfile.TemporaryDirectory() as tmp:
 binary=Path(tmp)/'core'; control=Path(tmp)/'addr';control.write_text('9 10'); i2clog=Path(tmp)/'i2c.log'
 subprocess.run(['g++','-std=c++17','-pthread','-Wall','-Wextra','-Wno-misleading-indentation','-DB572_DISCOVERY_IFACE="lo"','-I'+str(CORE),*[str(p) for p in CORE.glob('*.cpp')],str(ROOT/'tests/address_i2c_shim.cpp'),*['-Wl,--wrap='+x for x in ('open','close','ioctl','read','write')],'-o',str(binary)],check=True)
 p=subprocess.Popen([str(binary),TOKEN,'127.0.0.1','auto','/nonexistent_uart','/fake_b572_i2c@0x08,0x09,0x0A','/nonexistent_spi'],env={**os.environ,'B572_TEST_I2C_CONTROL':str(control),'B573_TEST_I2C_LOG':str(i2clog)},stdout=subprocess.DEVNULL)
 def req(cmd,local=True):
  with socket.create_connection(('127.0.0.1',50050 if local else 50051),timeout=10) as s:
   s.settimeout(40);s.sendall(((TOKEN+' ' if local else '')+cmd+'\n').encode());return json.loads(s.makefile('rb').readline())
 def devices():return req('SNAPSHOT')['devices']
 def dev(proto,addr):return next((d for d in devices() if d['protocol']==proto and d['address']==addr),None)
 def await_device(proto,addr,timeout=100):
  end=time.monotonic()+timeout
  while time.monotonic()<end:
   d=dev(proto,addr)
   if d:
    if d['ready']:return d
    req('PROBE '+d['channel']);d=dev(proto,addr)
    if d and d['ready']:return d
   time.sleep(.25)
  raise AssertionError((proto,addr,devices()))
 def send(d,payload):
  q=req('SUBMIT '+payload.hex(),False)['id'];r=req('SELECT '+q+' '+d['id']);return q,r
 try:
  time.sleep(3)
  check('invalid nonce and CRC cannot assign network IP',bool(seen) and all(d['address']=='UNASSIGNED' and not d['ready'] for d in devices() if d['protocol'].startswith('WIFI')))
  mode['valid']=True
  u1=await_device('WIFI_UDP',ips[0]+':5001');u2=await_device('WIFI_UDP',ips[1]+':5001')
  check('two concurrent IPs, distinct verified UDP routes',u1['id']!=u2['id'] and u1['reportedDeviceId']=='NET_A' and u2['reportedDeviceId']=='NET_B')
  check('no WiFi TCP route or channel registered',all(d['protocol']!='WIFI_TCP' for d in devices()) and all(not c['id'].startswith('wifi_tcp') for c in req('SNAPSHOT')['channels']))
  i1=await_device('I2C','0x09');i2=await_device('I2C','0x0A');check('two I2C addresses concurrently verified',i1['reportedDeviceId']=='I2C_09' and i2['reportedDeviceId']=='I2C_0A' and i1['id']!=i2['id'])
  for i,d in enumerate([u1,u2,i1,i2]):
   q,r=send(d,('MSG'+str(i)).encode());check('route '+d['address'],r['code']=='ACKED' and req('STATUS '+q,False)['target']==d['id'])
  check('network payloads isolated by target',all(peers[ip].received==[('MSG'+str(i)).encode()] for i,ip in enumerate(ips)))
  check('I2C payloads isolated by address',i2clog.read_text().splitlines()==['9 MSG2','10 MSG3'])
  peers[ips[0]].active=False
  mode['ips']=[ips[1]];q,r=send(u1,b'OLD');check('old network route blocked, pending retained',not r['ok'] and req('STATUS '+q,False)['code']=='WAITING_FOR_DESTINATION');req('CANCEL '+q)
  q,r=send(u2,b'B_LIVE');check('unaffected peer keeps its own route',r['code']=='ACKED' and peers[ips[1]].received[-1]==b'B_LIVE')
  control.write_text('10');q,r=send(i1,b'OLD_I');check('removed I2C address blocks old target',not r['ok'] and req('STATUS '+q,False)['code']=='WAITING_FOR_DESTINATION');req('CANCEL '+q)
  q,r=send(i2,b'I_LIVE');check('other I2C address remains operational',r['code']=='ACKED' and i2clog.read_text().splitlines()[-1]=='10 I_LIVE')
  # Reconnect A; independently verify and issue fresh generation.
  peers[ips[0]].active=True
  mode['ips']=ips.copy();u1new=await_device('WIFI_UDP',ips[0]+':5001');check('reconnect restores only removed route with new token',u1new['id']!=u1['id'] and u1new['reportedDeviceId']=='NET_A');q,r=send(u1new,b'BACK');check('reconnected route receives payload',r['code']=='ACKED' and peers[ips[0]].received[-1]==b'BACK')
  st=req('SNAPSHOT')['statistics'];check('session accounting and no unknown commits',st['submitted']==st['acked']+st['canceled'] and st['pending']==0 and st['deliveryUnknown']==0)
 finally:p.terminate();p.wait(timeout=5)
