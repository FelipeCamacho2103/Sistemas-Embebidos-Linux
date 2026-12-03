import datetime as dt
import json
import tempfile
import threading
import unittest
from pathlib import Path
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from mikasa import Store,TZ,read_node,Server,Handler,sync_once
from urllib.request import urlopen,Request

class Tests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory()
        self.store=Store(Path(self.tmp.name)/'db.sqlite',dict(Entrada='test',Bano='test',Habitacion='test'))
        self.start=dt.datetime(2026,12,2,12,0,tzinfo=TZ).timestamp()
    def tearDown(self):self.tmp.cleanup()
    def rule(self,region):self.store.add_rule(dict(name='Prueba',region=region,hhmm='12:00',grace=10),self.start-10)
    def result(self):return self.store.state()['runs'][0]['result']
    def test_door(self):
        self.rule('Entrada');self.store.observe('Entrada',{'Puerta_abierta':1},True,self.start+2);self.store.evaluate(self.start+3);self.assertEqual(self.result(),'cumplida')
    def test_bano(self):
        self.rule('Bano');self.store.observe('Bano',{'Presencia':1,'Entradas':2},True,self.start+2);self.store.evaluate(self.start+3);self.assertEqual(self.result(),'cumplida')
    def test_pir(self):
        self.rule('Habitacion');self.store.observe('Habitacion',{'Presencia':1,'Sonido':0},True,self.start+2);self.store.evaluate(self.start+3);self.assertEqual(self.result(),'cumplida')
    def test_audio_not_presence(self):
        self.rule('Habitacion')
        for t in range(0,11,2):self.store.observe('Habitacion',{'Presencia':0,'Sonido':1},True,self.start+t)
        self.store.evaluate(self.start+10);self.assertEqual(self.result(),'no cumplida');self.assertIsNotNone(self.store.pending(self.start+11))
    def test_no_duplicate(self):
        self.rule('Entrada')
        for t in range(0,11,2):self.store.observe('Entrada',{'Puerta_abierta':0},True,self.start+t)
        self.store.evaluate(self.start+10);self.store.evaluate(self.start+11);self.assertEqual(len(self.store.state()['runs']),1)
        r=self.store.pending(self.start+11);self.assertEqual(r['result'],'no cumplida');self.store.sent(r['id'],True);self.assertIsNone(self.store.pending(self.start+12))
    def test_offline(self):
        self.rule('Bano');self.store.observe('Bano',{},False,self.start+5);self.store.evaluate(self.start+10);self.assertEqual(self.result(),'no verificable')
    def test_other_zone(self):
        self.rule('Bano');self.store.observe('Habitacion',{'Presencia':1},True,self.start+1);self.store.evaluate(self.start+10);self.assertEqual(self.result(),'no verificable')
    def test_persistence(self):
        self.rule('Entrada');s=Store(self.store.path,self.store.sensors);self.assertEqual(s.state()['rules'][0]['region'],'Entrada')
    def test_cloud_sync_restart(self):
        r=dict(id=42,name='Remota',region='Bano',hhmm='12:00',grace=30,enabled=True)
        sync_once(self.store,[r]);sync_once(self.store,[r]);other=Store(self.store.path,self.store.sensors)
        sync_once(other,[r]);self.assertEqual(len(other.state()['rules']),1)
        sync_once(other,[dict(r,enabled=False)]);self.assertEqual(len(other.state()['rules']),0)
    def test_http_protocols(self):
        class H(BaseHTTPRequestHandler):
            def do_GET(self):
                data={'/door':b'{"node":"Entrada","door_open":1,"ready":1}', '/pir':b'{"node":"Habitacion","presence":1,"sound":0,"ready":1}', '/warm':b'{"node":"Habitacion","presence":1,"sound":0,"ready":0}', '/e18':b'zona=entrada presencia=DETECTADA entradas=13'}[self.path];self.send_response(200);self.end_headers();self.wfile.write(data)
            def log_message(self,*args):pass
        server=ThreadingHTTPServer(('127.0.0.1',0),H);threading.Thread(target=server.serve_forever,daemon=True).start();base='http://127.0.0.1:'+str(server.server_port)
        try:
            self.assertEqual(read_node('Entrada',base+'/door'),{'Puerta_abierta':1});self.assertEqual(read_node('Habitacion',base+'/pir'),{'Presencia':1,'Sonido':0});self.assertEqual(read_node('Bano',base+'/e18'),{'Presencia':1,'Entradas':13})
            with self.assertRaises(ValueError):read_node('Habitacion',base+'/warm')
            with self.assertRaises(ValueError):read_node('Habitacion',base+'/door')
        finally:server.shutdown();server.server_close()
    def test_dashboard_api(self):
        s=Server(('127.0.0.1',0),Handler);s.store=self.store;s.html=Path(__file__).with_name('index.html').read_bytes();s.hosts={f'127.0.0.1:{s.server_port}'};threading.Thread(target=s.serve_forever,daemon=True).start();base='http://127.0.0.1:'+str(s.server_port)
        try:
            self.assertIn(b'MIKASA',urlopen(base+'/').read());data=json.load(urlopen(base+'/api/state'));self.assertEqual(set(data['sensors']),{'Entrada','Bano','Habitacion'})
            req=Request(base+'/api/rules',data=json.dumps(dict(name='Prueba API',region='Bano',hhmm='10:30',grace=30)).encode(),headers={'Content-Type':'application/json','Origin':base});self.assertEqual(urlopen(req).status,201)
        finally:s.shutdown();s.server_close()
if __name__=='__main__':unittest.main()
