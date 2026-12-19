import argparse
import contextlib
import io
import json
import unittest
from unittest.mock import patch
import diagnostico as d

R = {'ieee':'0x44E2F8FFFE1843AE','nwk':23677,'type':8,'boot_id':3,'uptime_ms':500,
     'unix_seconds':0,'arg0':0xffffffff,'arg1':2,'first_uptime_ms':100,'first_arg0':1,
     'first_arg1':2,'repeats':3}
S = {'capacity':48,'count':1,'dropped':1,'storage_errors':2,'overwritten':3,'records':[R]}

class DiagnosticoTest(unittest.TestCase):
    def test_ieee_and_filters(self):
        self.assertEqual(d.ieee_arg('44:e2:f8:ff:fe:18:43:ae'), R['ieee'])
        self.assertIn('TX_FAIL', d.format_snapshot(S, R['ieee']))
        self.assertIn('Sin registros', d.format_snapshot(S, '0x0000000000000001'))
        with self.assertRaises(argparse.ArgumentTypeError):
            d.ieee_arg('not-an-ieee')

    def test_timing_and_counters(self):
        text = d.format_snapshot(S)
        for part in ('hora no disponible','descartados=1','sobrescritos=3',
                     'errores de almacenamiento=2','repeticiones=3','primera=100ms'):
            self.assertIn(part, text)
        self.assertIn('2024-01-01T00:00:00+00:00', d.utc_text(1704067200))
        self.assertIn('DESCONOCIDO(999)', d.format_snapshot({**S, 'records':[{**R,'type':999}]}))

    def test_unavailable_reports_real_counters(self):
        err = d.urllib.error.HTTPError('http://test', 503, 'unavailable', {},
              io.BytesIO(b'{"error":"diagnostics_unavailable","ready":false,"storage_errors":4,"dropped":2}'))
        out = io.StringIO()
        with patch.object(d.urllib.request, 'urlopen', side_effect=err), contextlib.redirect_stderr(out):
            self.assertEqual(d.main([]), 1)
        self.assertIn('HTTP 503', out.getvalue())
        self.assertIn('\"storage_errors\": 4', out.getvalue())

    def test_http_json_and_read_only(self):
        response = io.BytesIO(json.dumps(S).encode())
        out = io.StringIO()
        with patch.object(d.urllib.request, 'urlopen', return_value=response) as get, contextlib.redirect_stdout(out):
            self.assertEqual(d.main(['--json']), 0)
        self.assertEqual(json.loads(out.getvalue()), S)
        self.assertEqual(get.call_args.args[0], 'http://esp32-zigbee.local:8080/api/diagnostics')

if __name__ == '__main__':
    unittest.main()
