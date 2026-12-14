"""B59.1 lab: return a message already submitted by COM4. PC only selects route.
No SUBMIT from PC, no automatic retries, no modification of existing Core.
"""
import argparse,json,re,socket,sys

def req(port,cmd):
    with socket.create_connection(('127.0.0.1',port),timeout=5) as s:
        s.settimeout(40)
        s.sendall(('labtest51-local-only '+cmd+'\n').encode('ascii'))
        line=s.makefile('rb').readline(1024*1024)
        if not line: raise RuntimeError('No response')
        return json.loads(line)

def echo(port,pending,source_ip,device_id):
    q=[x for x in req(port,'QUEUE')['pending'] if x['id']==pending]
    if len(q)!=1: raise RuntimeError('Pending ID not found; check STATUS; do not resend blindly')
    q=q[0]
    if q['source']!='UDP' or q['sourceIp']!=source_ip:
        raise RuntimeError('Pending item is not UDP from expected COM4 IP')
    payload=q['payloadHex'].upper()
    text=bytes.fromhex(payload).decode('ascii')
    if not re.fullmatch(r'B59_[0-9A-F]{8}',text): raise RuntimeError('Not a B59 lab message')
    routes=[d for d in req(port,'SNAPSHOT')['devices'] if d['ready'] and d['infoState']=='VERIFIED' and d['reportedDeviceId']==device_id and d['protocol']=='WIFI_UDP' and d['address']==source_ip+':5001']
    if len(routes)!=1: raise RuntimeError('COM4 UDP route is not uniquely verified; do not SELECT')
    target=routes[0]['id']
    print(f'RX_FROM_ESP {source_ip} pending={pending} payload={text} hex={payload}',flush=True)
    print(f'ECHO_ROUTE {device_id} {target} {routes[0]["address"]}',flush=True)
    r=req(port,'SELECT '+pending+' '+target)
    if not(r.get('code')=='ACKED' and r.get('target')==target and r.get('source')=='UDP' and r.get('payloadHex')==payload and r.get('confirmation')=='APPLICATION_ACK_CRC16' and r.get('pendingId')==pending):
        raise RuntimeError(f'SELECT not confirmed: {r}; inspect STATUS; no automatic retry')
    status=req(port,'STATUS '+pending)
    if status!=r: raise RuntimeError(f'STATUS differs: {status}; inspect log')
    print(f'PASS ECHO {pending} {text} {payload} APPLICATION_ACK_CRC16',flush=True)
    print('Verify COM4 Web Debug lastHex and accepted increment; no PC-generated payload.',flush=True)
    return status

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--port',type=int,default=55050)
    p.add_argument('--pending',required=True)
    p.add_argument('--source-ip',default='192.168.38.217')
    p.add_argument('--device-id',default='00C96D5C3314')
    a=p.parse_args()
    if not re.fullmatch(r'pending-[0-9]{6,}',a.pending):p.error('Invalid pending ID')
    try:echo(a.port,a.pending,a.source_ip,a.device_id)
    except Exception as e:sys.exit(f'STOP: {e}')
if __name__=='__main__':main()
