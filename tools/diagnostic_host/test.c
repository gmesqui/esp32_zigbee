#include "idf.h"
#include "diagnostic_journal.c"
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>

static jmp_buf done;
static void (*worker)(void *);
static diagnostic_record_t pending[32];
static unsigned count;
static int phase, fail_write, has_blob, fail_open, fail_read, delays;
static int64_t clock_us;
static journal_blob_t stored;
static unsigned commits;
QueueHandle_t xQueueCreate(unsigned n, unsigned s) { assert(n == 32 && s == sizeof(pending[0])); return (void *)1; }
SemaphoreHandle_t xSemaphoreCreateMutex(void) { return (void *)2; }
int xSemaphoreTake(SemaphoreHandle_t x, unsigned t) { (void)x; (void)t; return 1; }
void xSemaphoreGive(SemaphoreHandle_t x) { (void)x; }
void vSemaphoreDelete(SemaphoreHandle_t x) { (void)x; }
void vQueueDelete(QueueHandle_t x) { (void)x; }
int xTaskCreate(void (*f)(void *), const char *n, unsigned stack, void *ctx, int priority, void *out) { (void)n;(void)stack;(void)ctx;(void)priority;(void)out;worker=f;return 1; }
int xQueueSend(QueueHandle_t q, const void *item, unsigned wait) { (void)q;(void)wait;if(count==32)return 0;pending[count++]=*(const diagnostic_record_t *)item;return 1; }
int xQueueReceive(QueueHandle_t q, void *out, unsigned wait) { (void)q;(void)wait;if(count){*(diagnostic_record_t *)out=pending[0];memmove(pending,pending+1,--count*sizeof(pending[0]));return 1;}if(!phase++){clock_us+=31000000;return 0;}longjmp(done,1); }
int64_t esp_timer_get_time(void) { return clock_us; }
uint32_t esp_random(void) { return 123; }
int nvs_open(const char *n, int mode, nvs_handle_t *h) { (void)n;(void)mode;if(fail_open-- > 0)return -1;*h=1;return 0; }
void vTaskDelay(unsigned t) { (void)t;if(++delays > 3)longjmp(done,1); }
int nvs_get_blob(nvs_handle_t h, const char *k, void *out, size_t *len) { (void)h;(void)k;if(fail_read-- > 0)return -1;if(!has_blob)return ESP_ERR_NVS_NOT_FOUND;assert(*len==sizeof(stored));memcpy(out,&stored,*len);return 0; }
int nvs_set_blob(nvs_handle_t h, const char *k, const void *data, size_t len) { (void)h;(void)k;assert(len==sizeof(stored));if(fail_write)return -1;memcpy(&stored,data,len);has_blob=1;return 0; }
int nvs_commit(nvs_handle_t h) { (void)h; commits++;return 0; }
static void run(void) { phase=0;delays=0; if(!setjmp(done))worker(NULL); }
static void reboot(void) { memset(&history,0,sizeof(history));queue=NULL;lock=NULL;atomic_store(&loaded,false);atomic_store(&dropped,0);atomic_store(&storage_errors,0);count=0;assert(diagnostic_journal_init()); }
int main(void) {
 reboot();diagnostic_snapshot_t snap;assert(diagnostic_journal_snapshot(&snap)&&!snap.ready);
 diagnostic_journal_record(DJ_TX_FAIL,1,7,10,20);diagnostic_journal_record(DJ_ONLINE,2,8,0,0);diagnostic_journal_record(DJ_TX_FAIL,1,7,10,21);run();
 assert(diagnostic_journal_snapshot(&snap)&&snap.ready&&snap.count==2&&snap.records[1].repeats==2&&snap.records[1].first_arg0==10&&snap.records[1].arg1==21&&commits==1);
 reboot();run();assert(diagnostic_journal_snapshot(&snap)&&snap.count==2&&snap.records[1].repeats==2);
 for(unsigned i=0;i<32;i++)diagnostic_journal_record(DJ_ONLINE,100+i,i,0,0);for(unsigned i=0;i<5;i++)diagnostic_journal_record(DJ_ONLINE,500+i,i,0,0);run();assert(diagnostic_journal_snapshot(&snap)&&snap.dropped==5);
 for(unsigned i=0;i<32;i++)diagnostic_journal_record(DJ_ONLINE,200+i,i,0,0);run();assert(diagnostic_journal_snapshot(&snap)&&snap.count==48&&snap.overwritten==18&&snap.dropped==5);
 reboot();run();assert(diagnostic_journal_snapshot(&snap)&&snap.count==48&&snap.overwritten==18&&snap.dropped==5);
 fail_write=1;diagnostic_journal_record(DJ_BOOT,0,0,0,0);run();assert(diagnostic_journal_snapshot(&snap)&&snap.storage_errors==1);fail_write=0;
 has_blob=0;reboot();diagnostic_journal_record(DJ_ONLINE,1,7,0,0);diagnostic_journal_record(DJ_OFFLINE_TIMEOUT,1,7,0,0);diagnostic_journal_record(DJ_ONLINE,1,7,0,0);run();
 assert(diagnostic_journal_snapshot(&snap)&&snap.count==3&&snap.records[0].type==DJ_ONLINE&&snap.records[1].type==DJ_OFFLINE_TIMEOUT&&snap.records[2].type==DJ_ONLINE);
 reboot();fail_open=1;fail_read=1;diagnostic_journal_record(DJ_TX_FAIL,9,9,5,0);run();
 assert(diagnostic_journal_snapshot(&snap)&&snap.ready&&snap.count==4&&snap.storage_errors==2);
 unsigned old_commits=commits;stored.version=99;reboot();diagnostic_journal_record(DJ_ONLINE,10,10,0,0);run();
 assert(diagnostic_journal_snapshot(&snap)&&!snap.ready&&count==1&&commits==old_commits&&stored.version==99);
 stored.version=JOURNAL_VERSION;run();assert(diagnostic_journal_snapshot(&snap)&&snap.ready&&snap.count==5&&count==0);
 has_blob=0;reboot();diagnostic_journal_record(DJ_TX_FAIL,0,2,1,1);diagnostic_journal_record(DJ_ONLINE,2,2,0,0);diagnostic_journal_record(DJ_TX_FAIL,0,2,1,2);run();
 assert(diagnostic_journal_snapshot(&snap)&&snap.count==3&&snap.records[0].type==DJ_TX_FAIL&&snap.records[1].type==DJ_ONLINE&&snap.records[2].type==DJ_TX_FAIL);
 has_blob=0;reboot();
 diagnostic_journal_record(DJ_TX_FAIL,0,2,1,1);diagnostic_journal_record(DJ_UNAVAILABLE,99,2,30,1);
 diagnostic_journal_record(DJ_TX_FAIL,0,2,1,2);diagnostic_journal_record(DJ_UNAVAILABLE,99,2,40,9);
 diagnostic_journal_record(DJ_ONLINE,99,2,0,0);
 diagnostic_journal_record(DJ_TX_FAIL,0,2,1,3);diagnostic_journal_record(DJ_UNAVAILABLE,99,2,50,1);run();
 assert(diagnostic_journal_snapshot(&snap)&&snap.count==5&&snap.records[0].repeats==2&&snap.records[0].first_arg1==1&&snap.records[0].arg1==2&&snap.records[1].repeats==2&&snap.records[1].first_arg0==30&&snap.records[1].arg0==40&&snap.records[2].type==DJ_ONLINE&&snap.records[3].repeats==1&&snap.records[4].repeats==1);
 puts("PASS diagnostic journal: restart, retries, invalid history, interleaved bursts, transitions, wrap, queue overflow and NVS failure");return 0;
}
