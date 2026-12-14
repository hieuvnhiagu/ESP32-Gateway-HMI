"""Read-only capacity and size checks via adb forward tcp:55050 tcp:50050."""
import argparse,json
from test_b59_echo import req
p=argparse.ArgumentParser();p.add_argument('--port',type=int,default=55050);p.add_argument('--bytes',type=int);p.add_argument('--device-id',default='6CF232A7DBCC');p.add_argument('--protocol',choices=['UART','I2C','SPI','WIFI_UDP']);a=p.parse_args()
for d in req(a.port,'SNAPSHOT')['devices']:
 if d.get('ready') and d.get('reportedDeviceId')==a.device_id and (not a.protocol or a.protocol==d['protocol']):
  cmd='CAPACITY '+d['id'] if a.bytes is None else 'CHECK_CAPACITY '+d['id']+' '+str(a.bytes)
  print(d['protocol'],json.dumps(req(a.port,cmd),ensure_ascii=False,indent=2))
