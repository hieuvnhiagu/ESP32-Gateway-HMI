"""Read-only B63 resource request over adb forward tcp:55050 tcp:50050."""
import argparse,json
from test_b59_echo import req
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--port',type=int,default=55050);a=p.parse_args()
 print(json.dumps(req(a.port,'RESOURCES'),indent=2,ensure_ascii=False))
