#include "mock_ti.h"
#include <ti/system_utils.h>
#include "../../shared/RpeSpatialProtocol.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
extern ISPHDEC1_Fxns SPHDEC1COPY_TI_ISPHDEC1COPY;
static ISPHDEC1_Cmd command;
static ISPHDEC1_DynamicParams params;
static ISPHDEC1_Status status;
static XDM1_SingleBufDesc input, output;
static ISPHDEC1_InArgs args;
static ISPHDEC1_OutArgs result;
static void *object, *translated;
static int allocations, calls, clientAlive, configurations;
static int fail(const char *name) {
    const char *value = getenv("EX04_MOCK_FAIL"); return value && !strcmp(value, name);
}
void System_procInit(void) { allocations = calls = configurations = 0; }
void System_procDeInit(void) { assert(!allocations && !clientAlive); puts("MOCK_CLEANUP_OK"); }
int Rpe_init(void) {
    const char *delay = getenv("EX04_MOCK_INIT_DELAY_MS");
    if (delay) {
        clock_t start = clock();
        double seconds = atof(delay) / 1000.0;
        while ((double)(clock() - start) / CLOCKS_PER_SEC < seconds) { }
    }
    return fail("init") ? -1 : 0;
}
void Rpe_deinit(void) { }
int Rpe_create(char *name, Rpe_Attributes *attr, void *p, Rpe_ClientHandle *h) {
    IALG_MemRec mem;
    (void)attr;
    assert(!strcmp(name, RPE_SPATIAL_COMPONENT));
    if (fail("create")) return -1;
    SPHDEC1COPY_TI_ISPHDEC1COPY.ialg.alloc((IALG_Params *)p, NULL, &mem);
    object = calloc(1, mem.size); assert(object);
    mem.base = object;
    SPHDEC1COPY_TI_ISPHDEC1COPY.ialg.init(object, &mem, NULL, (IALG_Params *)p);
    *h = object; clientAlive = 1; return 0;
}
int Rpe_delete(Rpe_ClientHandle h) {
    IALG_MemRec mem;
    assert(clientAlive && h == object);
    SPHDEC1COPY_TI_ISPHDEC1COPY.ialg.free(h, &mem);
    assert(mem.base == h); free(mem.base); object = NULL; clientAlive = 0;
    return fail("delete") ? -1 : 0;
}
int Rpe_acquireCallDescriptor(Rpe_ClientHandle h, int kind, Rpe_CallDescHandle *desc, ...) {
    va_list ap; assert(h == object);
    if (fail(kind == RPE_CALL_DESC_CONTROL ? "control_desc" : "process_desc")) return -1;
    va_start(ap, desc);
    if (kind == RPE_CALL_DESC_CONTROL) {
        *desc = &command;
        *va_arg(ap, ISPHDEC1_Cmd **) = &command;
        *va_arg(ap, ISPHDEC1_DynamicParams **) = &params;
        *va_arg(ap, ISPHDEC1_Status **) = &status;
    } else {
        *desc = &input;
        *va_arg(ap, XDM1_SingleBufDesc **) = &input;
        *va_arg(ap, XDM1_SingleBufDesc **) = &output;
        *va_arg(ap, ISPHDEC1_InArgs **) = &args;
        *va_arg(ap, ISPHDEC1_OutArgs **) = &result;
    }
    va_end(ap); return 0;
}
int Rpe_control(Rpe_CallDescHandle desc) {
    XDAS_Int8 *saved = status.data.buf;
    int rc;
    assert(desc == &command);
    if (command == XDM_GETBUFINFO && fail("getbufinfo")) return -1;
    if (command == XDM_SETPARAMS) {
        if (status.data.bufSize==sizeof(RpeSpatialConfig) && ++configurations>1 && fail("reconfigure")) return -1;
        assert((uintptr_t)status.data.buf == 0x12340000u);
        status.data.buf = translated;
    }
    rc = SPHDEC1COPY_TI_ISPHDEC1COPY.control(object, command, &params, &status);
    status.data.buf = saved;
    if (fail("version")) status.codecSelection = 0;
    if (command == XDM_SETPARAMS && fail("config_ack")) status.postFilter = 0;
    return rc;
}
int Rpe_process(Rpe_CallDescHandle desc) {
    int rc;
    assert(desc == &input);
    if (fail("hang")) { for (;;) { /* watchdog must terminate the process */ } }
    if (fail("process")) return -1;
    rc = SPHDEC1COPY_TI_ISPHDEC1COPY.process(object, &input, &output, &args, &result);
    if (fail("length")) --output.bufSize;
    return rc;
}
int SharedRegion_getEntry(int id, SharedRegion_Entry *entry) {
    if (fail("region")) return -1;
    (void)id; entry->isValid = 1; entry->cacheEnable = fail("cache"); return 0;
}
IHeap_Handle SharedRegion_getHeap(int id) { (void)id; return fail("heap") ? NULL : (void *)1; }
void *Memory_alloc(IHeap_Handle heap, size_t bytes, int alignment, void *p) {
    char step[32]; void *memory; /* alloc + signed int + terminator */
    (void)heap; (void)alignment; (void)p;
    snprintf(step, sizeof(step), "alloc%d", ++calls);
    if (fail(step)) return NULL;
    memory = malloc(bytes); assert(memory); ++allocations; return memory;
}
void Memory_free(IHeap_Handle heap, void *p, size_t bytes) {
    (void)heap; (void)bytes; assert(p && allocations > 0); --allocations; free(p);
}
int32_t Utils_translateLocalAdrToSystemAdr(Ptr p, Ptr *address) {
    if (fail("translate")) return -1;
    translated = p; *address = (Ptr)(uintptr_t)0x12340000u; return 0;
}
void Cache_inv(void *p, size_t bytes, int type, int wait) {
    assert(p == translated && (bytes == sizeof(RpeSpatialConfig) || bytes == sizeof(RpeMotionBank)));
    (void)type; (void)wait;
}
