#ifndef EX04_MOCK_TI_H
#define EX04_MOCK_TI_H
/* Only the SDK surface exercised by the production files, never a TI ABI test. */
#include <stdint.h>
#include <stddef.h>
typedef int Int;
typedef int Bool;
typedef void *Ptr;
typedef int16_t XDAS_Int16;
typedef int8_t XDAS_Int8;
typedef int32_t XDAS_Int32;
typedef void *IHeap_Handle;
typedef struct IALG_Obj { void *fxns; } IALG_Obj;
typedef IALG_Obj *IALG_Handle;
typedef struct { int size; } IALG_Params;
typedef struct { size_t size; int alignment, space, attrs; void *base; } IALG_MemRec;
typedef struct IALG_Fxns IALG_Fxns;
struct IALG_Fxns {
    void *id; void (*activate)(void);
    Int (*alloc)(const IALG_Params *, IALG_Fxns **, IALG_MemRec *);
    void (*control)(void); void (*deactivate)(void);
    Int (*free)(IALG_Handle, IALG_MemRec *);
    Int (*init)(IALG_Handle, const IALG_MemRec *, IALG_Handle, const IALG_Params *);
    void (*moved)(void); void (*numAlloc)(void);
};
#define IALG_EXTERNAL 1
#define IALG_PERSIST 1
#define IALG_EOK 0
#define TRUE 1
#define Cache_Type_ALL 7
#define ISPEECH1_PCM_COMPAND_DEFAULT 0
#define ISPHDEC1_EOK 0
#define ISPHDEC1_EFAIL -1
#define XDM_GETBUFINFO 1
#define XDM_GETSTATUS 2
#define XDM_SETPARAMS 3
#define XDM_RESET 4
#define XDM_SETDEFAULT 5
#define XDM_CLEARACCESSMODE_WRITE(v) ((v) &= ~2)
#define XDM_SETACCESSMODE_READ(v) ((v) |= 1)
#define XDM_CLEARACCESSMODE_READ(v) ((v) &= ~1)
#define XDM_SETACCESSMODE_WRITE(v) ((v) |= 2)
typedef struct { XDAS_Int8 *buf; XDAS_Int32 bufSize, accessMask; } XDM1_SingleBufDesc;
typedef struct { int minNumInBufs, minNumOutBufs, minInBufSize[1], minOutBufSize[1]; } XDM_AlgBufInfo;
typedef struct { XDAS_Int16 size, compandingLaw, packingType, codecSelection, bitRate, reserved; void *ptr; } ISPHDEC1_Params;
typedef struct { XDAS_Int16 size, postFilter; } ISPHDEC1_DynamicParams;
typedef struct { XDAS_Int16 size, postFilter; XDAS_Int32 extendedError;
    XDM1_SingleBufDesc data; XDAS_Int16 compandingLaw, packingType;
    XDM_AlgBufInfo bufInfo; XDAS_Int16 codecSelection, bitRate;
} ISPHDEC1_Status;
typedef struct { XDAS_Int16 size, frameType; XDM1_SingleBufDesc data; } ISPHDEC1_InArgs;
typedef struct { XDAS_Int16 size, dataSize; XDAS_Int32 extendedError; } ISPHDEC1_OutArgs;
typedef IALG_Obj *ISPHDEC1_Handle;
typedef int ISPHDEC1_Cmd;
typedef struct { IALG_Fxns ialg;
    XDAS_Int32 (*process)(ISPHDEC1_Handle, XDM1_SingleBufDesc *, XDM1_SingleBufDesc *, ISPHDEC1_InArgs *, ISPHDEC1_OutArgs *);
    XDAS_Int32 (*control)(ISPHDEC1_Handle, ISPHDEC1_Cmd, ISPHDEC1_DynamicParams *, ISPHDEC1_Status *);
} ISPHDEC1_Fxns;
typedef struct { int priority; uint32_t inBufCpuAccessMode, outBufCpuAccessMode,
    inOutBufCpuAccessMode; } Rpe_Attributes;
typedef void *Rpe_ClientHandle;
typedef void *Rpe_CallDescHandle;
#define RPE_PROCESSING_PRIORITY_MEDIUM 2
#define RPE_CPU_ACCESS_MODE_WRITE 2
#define RPE_CPU_ACCESS_MODE_READ 1
#define RPE_S_SUCCESS 0
#define RPE_CALL_DESC_CONTROL 1
#define RPE_CALL_DESC_PROCESS 2
#define IPC_SR_FRAME_BUFFERS_ID 0
int Rpe_init(void);
void Rpe_deinit(void);
int Rpe_create(char *, Rpe_Attributes *, void *, Rpe_ClientHandle *);
int Rpe_delete(Rpe_ClientHandle);
int Rpe_acquireCallDescriptor(Rpe_ClientHandle, int, Rpe_CallDescHandle *, ...);
int Rpe_control(Rpe_CallDescHandle);
int Rpe_process(Rpe_CallDescHandle);
void System_procInit(void);
void System_procDeInit(void);
typedef struct { int isValid, cacheEnable; } SharedRegion_Entry;
int SharedRegion_getEntry(int, SharedRegion_Entry *);
IHeap_Handle SharedRegion_getHeap(int);
void *Memory_alloc(IHeap_Handle, size_t, int, void *);
void Memory_free(IHeap_Handle, void *, size_t);
void Cache_inv(void *, size_t, int, int);
#endif
