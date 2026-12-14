"""B60.2 Core on Linux, ESP32 source/target simulated (not hardware)."""
import hashlib,json,os,socket,subprocess,tempfile,threading,time
from pathlib import Path
from test_b59_echo import req
ROOT=Path(__file__).resolve().parents[1]; CORE=ROOT/'AOSP/esp32_gateway'
ref=ROOT/'tests/test_udp_only_host.py'; ns={'__file__':str(ref)}
exec(compile(ref.read_text().split("ips=['127.0.0.2','127.0.0.3']",1)[0],str(ref),'exec'),ns)
SOURCE='00C96D5C3314'; TARGET='6CF232A7DBCC'; KEY='A'*32
ips=['127.0.0.2','127.0.0.3']; peers=[ns['Peer'](ip,16,id) for ip,id in zip(ips,[SOURCE,TARGET])]
# Extend mock target with B64 wire descriptor; source intentionally remains legacy.
old=peers[1].handle
def capacity_handle(q):
 if q[0]!=3:return old(q)
 a,n,x,y=q
 if getattr(peers[1], 'no_capacity',False):return bytes([0xee,n,a,0])
 if x==0:
  b=bytearray(34);b[:4]=bytes([1,16,0 if getattr(peers[1],'no_ota',False) else 1,0]);b[4:16]=TARGET.encode()
  for i,v in enumerate([210000,100000,0 if not b[2] else 1310720,4194304]):b[16+4*i:20+4*i]=v.to_bytes(4,'big')
  b[32:]=ns['crc'](b[:32]).to_bytes(2,'big')
  if getattr(peers[1],'bad_crc',False):b[30]^=1
  peers[1].capacity=b
 return bytes([0x83,n])+peers[1].capacity[2*x:2*x+2]
peers[1].handle=capacity_handle
for p in peers:threading.Thread(target=p.udp,daemon=True).start()
def discovery():
 with socket.socket(type=socket.SOCK_DGRAM) as s:
  s.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1);s.bind(('',5002));outs=[]
  for ip in ips:
   o=socket.socket(type=socket.SOCK_DGRAM);o.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1);o.bind((ip,5002));outs.append(o)
  while True:
   b,a=s.recvfrom(64)
   if len(b)==14 and b[:4]==b'GD\x01\x01' and ns['crc'](b[:12])==int.from_bytes(b[12:],'big'):
    for o in outs:o.sendto(ns['frame'](2,b[4:12]),a)
threading.Thread(target=discovery,daemon=True).start()
def tcp(cmd,ip=ips[0]):
 with socket.create_connection(('127.0.0.1',50051),timeout=10,source_address=(ip,0)) as s:
  s.settimeout(45);s.sendall((cmd+'\n').encode('ascii'));return json.loads(s.makefile('rb').readline())
def check(label,condition):
 assert condition,label;print('PASS '+label,flush=True)
with tempfile.TemporaryDirectory() as tmp:
 binary=Path(tmp)/'core'
 subprocess.run(['g++','-std=c++17','-pthread','-DB572_DISCOVERY_IFACE="lo"','-I'+str(CORE),*[str(p) for p in CORE.glob('*.cpp')],'-o',str(binary)],check=True)
 with open(Path(tmp)/'core.log','w+') as log:
  p=subprocess.Popen([str(binary),'labtest51-local-only','127.0.0.1','auto','/nonexistent_uart','/nonexistent_i2c@0x0A','/nonexistent_spi'],stdout=log,stderr=log,env={**os.environ,'B602_WEB_KEY':KEY,'B602_WEB_IP':ips[0],'B602_WEB_ID':SOURCE,'B65_FILE_DIR':str(Path(tmp)/'files')})
  try:
   deadline=time.monotonic()+30
   while time.monotonic()<deadline:
    try:
     ds=req(50050,'SNAPSHOT')['devices'];ready={d['reportedDeviceId']:d for d in ds if d['ready'] and d['protocol']=='WIFI_UDP'}
     if SOURCE in ready and TARGET in ready:break
    except OSError:pass
    time.sleep(.2)
   else:raise AssertionError('both UDP peers not verified')
   target=ready[TARGET]['id'];source=ready[SOURCE]['id']
   r=req(50050,'CAPACITY '+target);print(r,flush=True);check('B64 fresh capacity through real Core to mock UDP',r['code']=='CAPACITY_READ' and r['otaSlotBytes']==1310720 and r['fileStorageFreeBytes'] is None)
   for n,code in [(65536,'SIZE_FITS'),(1310720,'SIZE_FITS'),(1310721,'FILE_TOO_LARGE'),(0,'BAD_SIZE'),(4294967296,'BAD_SIZE')]:check('B64 size '+str(n),req(50050,f'CHECK_CAPACITY {target} {n}')['code']==code)
   check('B64 stale route rejected',req(50050,'CAPACITY D_stale')['code']=='TARGET_STALE_OR_UNVERIFIED')
   check('B64 legacy device no false capacity',req(50050,'CAPACITY '+source)['code']=='CAPACITY_UNAVAILABLE')
   peers[1].no_ota=True;check('B64 unavailable OTA rejected',req(50050,'CHECK_CAPACITY '+target+' 1')['code']=='OTA_SLOT_UNAVAILABLE');peers[1].no_ota=False
   peers[1].bad_crc=True;check('B64 corrupt descriptor rejected',req(50050,'CAPACITY '+target)['code']=='CAPACITY_INVALID');peers[1].bad_crc=False
   check('B64 remote query rejected',tcp('CAPACITY '+target)['code']=='READ_ONLY_REMOTE')
   def upload(data,name='test.bin',sha=None,key='labtest51-local-only'):
    with socket.create_connection(('127.0.0.1',50052),timeout=5) as x:
     x.settimeout(15);f=x.makefile('rb');x.sendall(f'FILE65 {key} {len(data)} {name}\n'.encode());r=json.loads(f.readline())
     if r.get('code')!='FILE_READY':return r
     x.sendall(data);x.sendall(((sha or hashlib.sha256(data).hexdigest())+'\n').encode());return json.loads(f.readline())
   def space65(key='labtest51-local-only'):
    with socket.create_connection(('127.0.0.1',50052),timeout=5) as x:
     x.sendall(f'FILE_SPACE65 {key}\n'.encode());return json.loads(x.makefile('rb').readline())
   def header65(n):
    with socket.create_connection(('127.0.0.1',50052),timeout=5) as x:
     x.sendall(f'FILE65 labtest51-local-only {n} oversize.bin\n'.encode());return json.loads(x.makefile('rb').readline())
   sp=space65();st=os.statvfs(Path(tmp)/'files');check('B65.3 actual filesystem capacity',sp['ok'] and sp['totalBytes']==st.f_blocks*st.f_frsize and sp['usedBytes']+sp['freeBytes']==sp['totalBytes'] and sp['availableBytes']<=sp['freeBytes'])
   check('B65.3 effective allowance',sp['maxFileBytes']==min(sp['transportMaxBytes'],max(0,(sp['availableBytes']-sp['reserveBytes'])//st.f_frsize*st.f_frsize)))
   check('B65.3 unauthorized storage query',space65('wrong')['code']=='UNAUTHORIZED')
   check('B65.3 HTTP compatibility ceiling',header65(2147483648)['code']=='FILE_SIZE_LIMIT')
   if sp['maxFileBytes']<sp['transportMaxBytes']:check('B65.3 exceeds live allowance rejected',header65(sp['maxFileBytes']+1)['code']=='PI4_NO_SPACE')
   else:print('SKIP live disk boundary (transport ceiling binds)',flush=True)
   check('B65.3 HMI storage snapshot',req(50050,'FILES')['storage']['totalBytes']==sp['totalBytes'])
   small=bytes(range(256))*256; big=bytes(range(256))*8192
   a65=upload(small,'test64.bin');check('B65 real TCP binary stored 64KiB',a65['code']=='FILE_STORED' and a65['file']['size']==65536 and a65['file']['sha256']==hashlib.sha256(small).hexdigest())
   b65=upload(big,'test2m.bin');check('B65 real TCP binary stored 2MiB',b65['code']=='FILE_STORED' and b65['file']['size']==2097152)
   def status65(f,key='labtest51-local-only',sha=None):
    with socket.create_connection(('127.0.0.1',50052),timeout=5) as x:
     x.sendall(f"FILE_STATUS65 {key} {f['id']} {sha or f['sha256']}\n".encode());return json.loads(x.makefile('rb').readline())
   check('B65.2 waiting before HMI check',status65(a65['file'])['code']=='WAITING_FOR_CHECK')
   check('B65.2 wrong token rejected',status65(a65['file'],key='wrong')['code']=='UNAUTHORIZED')
   check('B65.2 wrong digest rejected',status65(a65['file'],sha='0'*64)['code']=='FILE_NOT_FOUND')
   for r65,blob,expected in [(a65,small,'SIZE_FITS'),(b65,big,'FILE_TOO_LARGE')]:
    f65=r65['file'];check('B65 exact disk bytes '+f65['name'],next((Path(tmp)/'files').glob(f65['id']+'_*')).read_bytes()==blob)
    rr65=req(50050,'CHECK_FILE '+f65['id']+' '+target);check('B65 actual file size '+expected,rr65['code']==expected and rr65['requestedBytes']==len(blob) and rr65['file']==f65)
    sr=status65(f65);check('B65.2 Web mirrors HMI '+expected,sr['code']=='CHECK_RESULT' and sr['result']==rr65 and sr['ageMs']>=0)
   rr=req(50050,'CHECK_FILE '+a65['file']['id']+' D_stale');check('B65.2 failed check replaces old success',status65(a65['file'])['result']['code']=='TARGET_STALE_OR_UNVERIFIED')
   for size65,expect65 in [(1310720,'SIZE_FITS'),(1310721,'FILE_TOO_LARGE')]:
    boundary=upload(b'z'*size65,'boundary.bin')['file'];check('B65 actual boundary '+str(size65),req(50050,'CHECK_FILE '+boundary['id']+' '+target)['code']==expect65);req(50050,'DELETE_FILE '+boundary['id'])
   if space65()['maxFileBytes']>=36*1024*1024:
    large=bytes(range(256))*(9*1024*1024//256);largeFiles=[]
    for i in range(4):
     u=upload(large,f'large{i}.bin');check('B65.3 stores 9 MiB file '+str(i),u['code']=='FILE_STORED' and u['file']['sha256']==hashlib.sha256(large).hexdigest());largeFiles.append(u['file'])
    check('B65.3 cumulative >32 MiB',space65()['storedBytes']>=36*1024*1024)
    check('B65.3 HMI oversized OTA',req(50050,'CHECK_FILE '+largeFiles[0]['id']+' '+target)['code']=='FILE_TOO_LARGE')
    for f in largeFiles:check('B65.3 delete large '+f['name'],req(50050,'DELETE_FILE '+f['id'])['code']=='FILE_DELETED')
    check('B65.3 storage count after delete',space65()['fileCount']==2 and space65()['storedBytes']==len(small)+len(big))
   else:print('SKIP 36 MiB regression (insufficient host disk)',flush=True)
   check('B65 read-only capacity',req(50050,'CAPACITY '+target)['code']=='CAPACITY_READ')
   check('B65 bad SHA rejected',upload(small,'bad.bin','0'*64)['code']=='SHA256_MISMATCH')
   check('B65 invalid name rejected',upload(small,'../bad.bin')['code']=='BAD_HEADER')
   check('B65 wrong token rejected',upload(small,key='wrong')['code']=='UNAUTHORIZED')
   with socket.create_connection(('127.0.0.1',50052),timeout=5) as x:
    x.sendall(b'FILE65 labtest51-local-only 65536 partial.bin\n');f=x.makefile('rb');check('B65 partial transfer accepted header',json.loads(f.readline())['code']=='FILE_READY');x.sendall(b'partial');x.shutdown(socket.SHUT_WR);check('B65 partial discarded',json.loads(f.readline())['code']=='FILE_INCOMPLETE')
   check('B65 only committed files listed',len(req(50050,'FILES')['files'])==2 and not list((Path(tmp)/'files').glob('.upload-*')))
   check('B65 remote file list denied',tcp('FILES')['code']=='READ_ONLY_REMOTE')
   check('B65 local deletion',req(50050,'DELETE_FILE '+a65['file']['id'])['code']=='FILE_DELETED' and len(req(50050,'FILES')['files'])==1)
   check('B65.2 deleted receipt unavailable',status65(a65['file'])['code']=='FILE_NOT_FOUND')
   check('B64 checks never deliver payload',not peers[0].received and not peers[1].received)
   rr=req(50050,'RESOURCES')
   for _ in range(8):
    if rr.get('ok') and rr.get('cpuPct') is not None and rr.get('gatewayCpuPct') is not None:break
    time.sleep(1);rr=req(50050,'RESOURCES')
   check('B63 live resource endpoint',rr['ok'] and rr['pid']==p.pid and rr['ramBytes']>0 and rr['gatewayRssBytes']>0 and 0<=rr['cpuPct']<=100 and 0<=rr['gatewayCpuPct']<=100 and len(rr['history'])>=2)
   check('B63 remote resources rejected',tcp('RESOURCES')['code']=='READ_ONLY_REMOTE')
   with socket.create_connection(('127.0.0.1',50050),timeout=5) as x:
    x.sendall(b'wrong-token RESOURCES\n');check('B63 wrong local token rejected',json.loads(x.makefile('rb').readline())['code']=='UNAUTHORIZED')
   check('wrong key rejected',tcp('WEB_ROUTES '+'B'*32)['code']=='WEB_UNAUTHORIZED')
   check('wrong source IP rejected',tcp('WEB_ROUTES '+KEY,ips[1])['code']=='WEB_UNAUTHORIZED')
   routes=tcp('WEB_ROUTES '+KEY)['devices'];check('only verified destination; source excluded',len(routes)==1 and routes[0]['deviceId']==TARGET)
   check('source route rejected by Core',tcp('WEB_SEND '+KEY+' '+ready[SOURCE]['id']+' 01')['code']=='SOURCE_IS_DESTINATION')
   check('stale route rejected',tcp('WEB_SEND '+KEY+' D_stale 01')['code']=='TARGET_STALE_OR_UNVERIFIED')
   check('17 byte file rejected',tcp('WEB_SEND '+KEY+' '+routes[0]['id']+' '+'AA'*17)['code']=='BAD_PAYLOAD')
   with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as s:
    s.bind((ips[0],0));s.settimeout(10);s.sendto(('WEB_SEND '+KEY+' '+routes[0]['id']+' 01\n').encode(),('127.0.0.1',50051));r=json.loads(s.recv(256));check('UDP cannot execute new TCP command',r['code']=='WEB_UNAUTHORIZED')
   data=bytes(range(16));r=tcp('WEB_SEND '+KEY+' '+routes[0]['id']+' '+data.hex().upper());check('Wi-Fi TCP -> Core -> selected UDP destination, byte-exact ACK',r['code']=='ACKED' and r['confirmation']=='APPLICATION_ACK_CRC16' and r['payloadHex']==data.hex().upper() and peers[1].received==[data] and peers[0].received==[])
   check('same pending result by HMI STATUS',req(50050,'STATUS '+r['pendingId'])==r)
   snapshot=tcp('WEB_DEBUG '+KEY);d=next(d for d in snapshot['devices'] if d['reportedDeviceId']==TARGET and d['ready']);m=d['payloadMetrics'];check('Core actual measurements reflect 16 payload bytes',snapshot['ingressTcpBytes']==16 and m['ackedBytes']==16 and m['acked']==1 and m['lastAckUs']>0 and m['lastPayloadBps']>0)
   check('debug resource and log returned',snapshot['resources']['ramBytes']>0 and len(snapshot['deliveryEvents'])>=2)
   print('PASS B63 Linux Core with simulated Wi-Fi peers',flush=True)
  finally:p.terminate();p.wait(timeout=5);log.seek(0);print(log.read()[-3000:])
