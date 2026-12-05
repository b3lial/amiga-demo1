#include <clib/exec_protos.h>
#include <devices/timer.h>
#include <exec/io.h>
#include <exec/types.h>

#include "timecontroller.h"

struct MsgPort *timerPort = NULL;
struct timerequest *timerReq = NULL;

BOOL openTimer(void) {
    timerPort = CreateMsgPort();
    if (timerPort == NULL) {
        return FALSE;
    }

    timerReq = (struct timerequest *)CreateIORequest(timerPort, sizeof(struct timerequest));
    if (timerReq == NULL) {
        DeleteMsgPort(timerPort);
        timerPort = NULL;
        return FALSE;
    }

    if (OpenDevice((CONST_STRPTR)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)timerReq, 0) != 0) {
        DeleteIORequest((struct IORequest *)timerReq);
        DeleteMsgPort(timerPort);
        timerReq = NULL;
        timerPort = NULL;
        return FALSE;
    }

    return TRUE;
}

void closeTimer(void) {
    if (timerReq != NULL) {
        CloseDevice((struct IORequest *)timerReq);
        DeleteIORequest((struct IORequest *)timerReq);
        timerReq = NULL;
    }

    if (timerPort != NULL) {
        DeleteMsgPort(timerPort);
        timerPort = NULL;
    }
}

ULONG getSystemTime(void) {
    struct timeval currentTime;

    if (timerReq == NULL) {
        return 0;
    }

    timerReq->tr_node.io_Command = TR_GETSYSTIME;
    DoIO((struct IORequest *)timerReq);

    currentTime = timerReq->tr_time;

    return currentTime.tv_secs;
}

//----------------------------------------
BOOL sleepMicroseconds(ULONG microseconds) {
    if (timerReq == NULL) {
        return FALSE;
    }

    // TR_ADDREQUEST on the timer device (opened in UNIT_MICROHZ mode) treats
    // tr_time as a relative delay in microseconds and keeps the request
    // in-flight until it elapses. DoIO() blocks the calling task until then,
    // so lower priority tasks (e.g. background precomputation) get the CPU.
    // Same DoIO mechanism the working getSystemTime() above relies on.
    timerReq->tr_node.io_Command = TR_ADDREQUEST;
    timerReq->tr_time.tv_sec = microseconds / 1000000;
    timerReq->tr_time.tv_usec = microseconds % 1000000;

    return (DoIO((struct IORequest *)timerReq) == 0);
}
