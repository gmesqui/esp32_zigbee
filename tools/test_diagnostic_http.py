"""Exercise the real diagnostic HTTP handler with bounded fake HTTP/journal APIs."""
import json
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'main/ws_transport.c').read_text()
start = source.index('static esp_err_t web_get_diagnostics_handler(')
end = source.index('\nstatic esp_err_t ', start + 1)
handler = source[start:end]
assert '.uri = "/api/diagnostics"' in source
pre = r'''
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "diagnostic_journal.h"
typedef int esp_err_t;
#define HTTPD_500_INTERNAL_SERVER_ERROR 500
#define ESP_OK 0
typedef struct { int status; } httpd_req_t;
typedef struct { httpd_req_t *req; } web_json_stream_t;
static int scenario;
bool diagnostic_journal_snapshot(diagnostic_snapshot_t *s) {
 if (scenario == 1) return false;
 s->ready = scenario != 2; s->count = 1; s->dropped = 3; s->storage_errors = 4; s->overwritten = 5;
 s->records[0] = (diagnostic_record_t){.ieee=UINT64_MAX,.nwk=65535,.type=12,.boot_id=0xffffffff,.uptime_ms=123,.unix_seconds=0,.arg0=6,.arg1=7,.first_uptime_ms=8,.first_arg0=9,.first_arg1=10,.repeats=11};
 return true;
}
static void web_resp_close_after_send(httpd_req_t *r) {(void)r;}
static void httpd_resp_set_status(httpd_req_t *r,const char *s) {r->status=atoi(s);}
static void httpd_resp_set_type(httpd_req_t *r,const char *s) {(void)r;(void)s;}
static int httpd_resp_sendstr(httpd_req_t *r,const char *s) {(void)r; fputs(s,stdout);return 0;}
static int web_send_error_json(httpd_req_t *r,int status,const char *c,const char *m) {(void)c;(void)m;r->status=status;return 0;}
static void web_json_stream_init(web_json_stream_t *s,httpd_req_t *r) {s->req=r;}
static void web_json_stream_printf(web_json_stream_t *s,const char *fmt,...) {(void)s;va_list ap;va_start(ap,fmt);vprintf(fmt,ap);va_end(ap);}
static void web_json_stream_text(web_json_stream_t *s,const char *text) {(void)s; fputs(text,stdout);}
static int web_json_stream_finish(web_json_stream_t *s) {(void)s; return 0;}
'''
post = r'''
int main(int argc,char **argv) {httpd_req_t r={0};scenario=argc>1?atoi(argv[1]):0;int x=web_get_diagnostics_handler(&r);fprintf(stderr,"%d %d",r.status,x);return 0;}
'''
with tempfile.TemporaryDirectory() as tmp:
    c = Path(tmp) / 'test.c'
    exe = Path(tmp) / 'test'
    c.write_text(pre + handler + post)
    subprocess.run(['cc', '-std=c11', '-Wall', '-Werror', '-I', str(root / 'main'), str(c), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)], check=True, text=True, capture_output=True)
    data = json.loads(result.stdout)
    assert (data['count'], data['dropped'], data['storage_errors'], data['overwritten']) == (1, 3, 4, 5)
    record = data['records'][0]
    assert record['ieee'] == '0xFFFFFFFFFFFFFFFF' and record['boot_id'] == 0xffffffff
    assert (record['first_uptime_ms'], record['first_arg0'], record['first_arg1'], record['repeats']) == (8, 9, 10, 11)
    for scenario in ('1', '2'):
        result = subprocess.run([str(exe), scenario], check=True, text=True, capture_output=True)
        body = json.loads(result.stdout)
        assert result.stderr == '503 0' and body['error'] == 'diagnostics_unavailable'
        if scenario == '1':
            assert 'ready' not in body and 'storage_errors' not in body and 'dropped' not in body
        else:
            assert body['ready'] is False and body['storage_errors'] == 4 and body['dropped'] == 3
print('PASS: diagnostic HTTP serialization and unavailable snapshots')
