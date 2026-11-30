import ctypes, hashlib, hmac, http.client, io, json, os, secrets, socket, struct
import subprocess, tempfile, threading, time, unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from PIL import Image
KEY=bytes(range(32))
BASE='/api/harmony_touch_spotify/v1/'
def tag(prefix,body):
 return hmac.digest(KEY,prefix.encode()+body,'sha256').hex()
class HA(BaseHTTPRequestHandler):
 events=[]
 native=False
 def do_GET(self): self.answer()
 def do_POST(self): self.answer()
 def answer(self):
  body=self.rfile.read(int(self.headers.get('Content-Length',0)))
  nonce=self.headers['X-Touch-Nonce']
  route=self.path.removeprefix(BASE)
  assert self.headers['X-Touch-Proof']==tag(f'req\n{self.command}\n{route}\n{self.headers["X-Touch-Time"]}\n{nonce}\n',body)
  self.events.append((route,body))
  val=b'upstream-'+route.encode()
  if self.native and route=='devices':
   label=b'Example Lamp'
   val=bytes((2,0,0,1,0,len(label)))+label+bytes((2,))+bytes(range(1,9))
  if self.native and route=='device_action':
   assert body==b'0102030405060708'
   val=b''

  self.send_response(200)
  self.send_header('X-Touch-Proof',tag(f'resp\n{nonce}\n200\n',val))
  self.send_header('Content-Length',str(len(val))); self.end_headers()
  self.wfile.write(val)
 def log_message(self,*args):pass
class TestRouter(unittest.TestCase):
 def test_combined(self): self.scenario(False)
 def test_standalone(self): self.scenario(True)
 def scenario(self,solo):
  ha=ThreadingHTTPServer(('127.0.0.1',0),HA)
  th=threading.Thread(target=ha.serve_forever,daemon=True);th.start()
  self.addCleanup(ha.server_close);self.addCleanup(ha.shutdown)
  with tempfile.TemporaryDirectory() as t:
   p=Path(t)
   (p/'peer').write_text(f'127.0.0.1 {ha.server_port} {KEY.hex()}\n')
   (p/'peer').chmod(0o600)
   (p/'local.key').write_text(KEY.hex()+'\n'); (p/'local.key').chmod(0o600)
   if solo: ha.shutdown()
   HA.events.clear()
   (p/'client').write_text('a'*32)
   (p/'refresh').write_text('FakeRefresh')
   (p/'state.json').write_text(json.dumps({
     'is_playing':True,'progress_ms':12343,'device':{'name':'Test','id':'abc'},
     'item':{'name':'Álbum','duration_ms':190000,'artists':[{'name':'Artist'}],
             'album':{'images':[{'url':'https://i.scdn.co/image/one','width':64},{'url':'https://i.scdn.co/image/hq','width':300},{'url':'https://i.scdn.co.evil/image/no','width':160}]}}
   }))
   Image.open('../art-radio/synthetic-cover.jpg').convert('RGB').resize((300,300)).save(p/'art.jpg', quality=94)
   fetch=p/'hub_fetch'
   fetch.write_text("""#!/usr/bin/env python3
import sys, pathlib
d=pathlib.Path(__file__).parent
a=sys.argv
u=a[-1]; method=a[a.index('-X')+1]
if u.endswith('/api/token'):
 assert 'FakeRefresh' in pathlib.Path(a[a.index('--data-file')+1]).read_text()
 status,body=200,b'{"access_token":"FakeAccess","expires_in":3600}'
elif u=='https://api.spotify.com/v1/me/player':
 assert 'FakeAccess' in pathlib.Path(a[a.index('--header-file')+1]).read_text()
 status,body=200,(d/'state.json').read_bytes()
elif u=='https://i.scdn.co/image/hq':
 assert '--header-file' not in a
 status,body=200,(d/'art.jpg').read_bytes()
elif u=='https://api.spotify.com/v1/me/player/pause?device_id=abc' and method=='PUT':
 (d/'acted').write_text('pause');status,body=204,b''
else:
 status,body=500,b''
pathlib.Path(a[a.index('--status-file')+1]).write_text('status='+str(status)+'\\n')
pathlib.Path(a[a.index('-o')+1]).write_bytes(body)
""")
   fetch.chmod(0o700)
   with socket.socket() as tmp:
    tmp.bind(('127.0.0.1',0));port=tmp.getsockname()[1]
   r=subprocess.Popen(['./router-host',str(port),'-' if solo else str(p/'peer'),t,t])
   def req(route,body=b'',*,nonce=None,corrupt=False):
    nonce=nonce or secrets.token_hex(16); stamp=str(int(time.time()))
    method='POST' if body else 'GET'
    sig=tag(f'req\n{method}\n{route}\n{stamp}\n{nonce}\n',body)
    h={'X-Touch-Time':stamp,'X-Touch-Nonce':nonce,'X-Touch-Proof':'f'*64 if corrupt else sig}
    c=http.client.HTTPConnection('127.0.0.1',port,timeout=3);c._http_vsn=10;c._http_vsn_str='HTTP/1.0'
    try:
     c.request(method,BASE+route,body,h);res=c.getresponse();d=res.read();proof=res.getheader('X-Touch-Proof')
     if proof:self.assertEqual(proof,tag(f'resp\n{nonce}\n{res.status}\n',d))
     return res.status,d
    finally:c.close()
   try:
    time.sleep(.1)
    self.assertEqual(req('snapshot',corrupt=True),(403,b''))
    self.assertEqual(req('delete'),(404,b''))
    self.assertEqual(req('snapshot')[0],503)
    for _ in range(40):
     time.sleep(.1); st,d=req('snapshot')
     if st==200 and int.from_bytes(d[11:15],'big'):break
    self.assertEqual(st,200)
    v,state,flags,progress,dur,art,a,b,c=struct.unpack('>BBBIIIBBB',d[:18])
    self.assertEqual((v,state,flags,progress,dur),(1,1,7,12343,190000))
    self.assertEqual(d[18:18+a].decode(),'Álbum')
    self.assertTrue(art)
    st,art_bytes=req('cover')
    self.assertEqual(st,200)
    self.assertEqual(int.from_bytes(art_bytes[:4],'big'),art)
    self.assertEqual(Image.open(io.BytesIO(art_bytes[4:])).size,(80,80))
    self.assertLessEqual(len(art_bytes)-4,2048)
    self.assertEqual(req('cover-v2',corrupt=True),(403,b''))
    st,v2=req('snapshot-v2')
    self.assertEqual(st,200)
    self.assertEqual((v2[0],v2[1:-8]),(2,d[1:]))
    st,c2=req('cover-v2')
    self.verify_native_peer(port,c2)
    self.assertEqual(st,200)
    self.assertEqual(c2[:8],v2[-8:])
    self.assertEqual(c2[:8],hashlib.sha256(c2[16:]).digest()[:8])
    w,h,crc=struct.unpack('>HHI',c2[8:16])
    import zlib
    self.assertEqual(zlib.crc32(c2[16:]),crc)
    self.assertGreaterEqual(w,80)
    self.assertGreater(len(c2),2052)
    im=Image.open(io.BytesIO(c2[16:]))
    self.assertEqual((im.size,im.mode,im.format),((w,h),'RGB','JPEG'))
    (p/'snapshot-v2.bin').write_bytes(v2)
    (p/'cover-v2.bin').write_bytes(c2)
    subprocess.run(['../art-radio/test_session', 'provider', str(p/'snapshot-v2.bin'), str(p/'cover-v2.bin')], check=True)


    nonce=secrets.token_hex(16)
    self.assertEqual(req('control',b'2',nonce=nonce),(200,b''))
    self.assertEqual(req('control',b'2',nonce=nonce),(403,b''))
    self.assertEqual((p/'acted').read_text(),'pause')
    htt=[('inventory',b''),('devices',b''),('device_action',b'aaefefefef012341')]
    for route,body in htt:self.assertEqual(req(route,body),(404,b'') if solo else (200,b'upstream-'+route.encode()))
    self.assertEqual(HA.events,[] if solo else htt)
    if os.environ.get('HARMONY_NATIVE_TEST'):
     time.sleep(1.03)
     (p/'acted').unlink()
     HA.events.clear()
     HA.native=True
     try:
      subprocess.run(['../paired-native/test_native','0' if solo else '1'],
                     env={**os.environ,'MUSIC_TEST_PEER':str(port)},check=True,timeout=25)
     finally: HA.native=False
     self.assertEqual((p/'acted').read_text(),'pause')
     if not solo:
      self.assertIn(('devices',b''),HA.events)
      self.assertIn(('device_action',b'0102030405060708'),HA.events)
     else:self.assertEqual(HA.events,[])

   finally:
    r.terminate();r.wait(timeout=3)
 def verify_native_peer(self,port,cover):
  lib=ctypes.CDLL('./native_peer-host.so')
  ptr=ctypes.POINTER(ctypes.c_ubyte)
  key=(ctypes.c_ubyte*32).from_buffer_copy(KEY)
  size=ctypes.c_size_t
  lib.np_v2_request.argtypes=(ptr,ctypes.c_char_p,ctypes.c_char_p,ctypes.c_char_p,ctypes.c_char_p,ctypes.c_char_p,size)
  lib.np_v2_reply.argtypes=(ptr,ctypes.c_char_p,ctypes.c_void_p,size,ctypes.POINTER(ptr),ctypes.POINTER(size))
  nonce=secrets.token_hex(16).encode()
  request=ctypes.create_string_buffer(512)
  route=b'cover-v2'
  n=lib.np_v2_request(key,route,nonce,str(int(time.time())).encode(),f'127.0.0.1:{port}'.encode(),request,512)
  self.assertGreater(n,0)
  with socket.create_connection(('127.0.0.1',port),timeout=3) as conn:
   conn.sendall(request.raw[:n])
   with conn.makefile('rb') as f: raw=f.read()
  def check(wire,expected,active_nonce=nonce):
   p=ptr();z=size(0)
   result=lib.np_v2_reply(key,active_nonce,wire,len(wire),ctypes.byref(p),ctypes.byref(z))
   self.assertEqual(result,expected)
   return bytes(p[:z.value]) if p else None
  self.assertEqual(check(raw,200),cover)
  self.assertIsNone(check(raw[:-1],-1))
  self.assertIsNone(check(raw+b'!',-1))
  self.assertIsNone(check(raw[:-1]+bytes([raw[-1]^1]),-1))
  self.assertIsNone(check(raw,-1,b'0'*32))
  self.assertIsNone(check(raw.replace(b'Content-Length:',b'Transfer-Encoding: chunked\r\nContent-Length:',1),-1))
  self.assertIsNone(check(raw.replace(b'Content-Length:',b'Content-Length: 0\r\nContent-Length:',1),-1))
if __name__=='__main__':unittest.main()
