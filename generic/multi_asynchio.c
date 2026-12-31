/* multi_asynchio.c -- Drive a libcurl multi handle from Tcl events.
 * SPDX-License-Identifier: TCL
 */
#include "multi_asynchio.h"

#ifndef _WIN32
static void
Timeout(ClientData clientData)
{
    struct curlMultiObjData* multi = clientData;
    multi->async->timer = NULL;
    if (multi->deletePending) return;
    if (multi->busy) {
        multi->async->timeoutPending = 1;
        return;
    }
    TclCurl_AsyncAction(multi, CURL_SOCKET_TIMEOUT, 0);
}

/* Libcurl requests a replacement deadline, including the initial wakeup
 * from curl_multi_add_handle. Even a zero delay must return to Tcl first. */
static int
SetTimer(CURLM* handle, long ms, void* clientData)
{
    struct curlMultiObjData* multi = clientData;
    struct TclCurlAsync* async = multi->async;
    (void)handle;

    if (async->timer) Tcl_DeleteTimerHandler(async->timer);
    async->timer = NULL;
    async->timeoutPending = 0;
    if (ms >= 0 && !multi->deletePending && !async->failed) {
        async->timer = Tcl_CreateTimerHandler(ms > INT_MAX ? INT_MAX : (int)ms,
                Timeout, multi);
    }
    return 0;
}

static void
StopWatching(struct curlMultiObjData* multi)
{
    curl_multi_setopt(multi->mcurl, CURLMOPT_SOCKETFUNCTION, NULL);
    curl_multi_setopt(multi->mcurl, CURLMOPT_TIMERFUNCTION, NULL);
    curl_multi_setopt(multi->mcurl, CURLMOPT_SOCKETDATA, NULL);
    curl_multi_setopt(multi->mcurl, CURLMOPT_TIMERDATA, NULL);
    SetTimer(multi->mcurl, -1, multi);
    TclCurl_AsyncDeleteFiles(multi);
}

/* Only Tcl readiness and timer handlers advance the asynchronous driver.
 * Libcurl can invoke -writeproc, change watches or delete commands here. */
void
TclCurl_AsyncAction(struct curlMultiObjData* multi, curl_socket_t fd, int events)
{
    Tcl_Interp* interp = multi->interp;
    Tcl_InterpState saved;
    CURLMcode code;

    Tcl_Preserve(multi);
    Tcl_Preserve(interp);
    saved = Tcl_SaveInterpState(interp, TCL_OK);
    multi->busy = 1;
    do {
        code = curl_multi_socket_action(multi->mcurl, fd, events,
                &multi->runningTransfers);
    } while (code == CURLM_CALL_MULTI_PERFORM);
    TclCurl_MultiDriveDone(multi);

    /* A completion may remove handles or delete the multi. Run it only
     * after libcurl has returned and the busy guard has been lifted. */
    if (code == CURLM_OK) {
        TclCurl_MultiDeliver(multi);
    } else if (!multi->deletePending) {
        multi->async->failed = 1;
        StopWatching(multi);
        Tcl_SetObjResult(interp, Tcl_NewStringObj(curl_multi_strerror(code), -1));
        Tcl_BackgroundException(interp, TCL_ERROR);
    }
    Tcl_RestoreInterpState(interp, saved);
    Tcl_Release(multi);
    Tcl_Release(interp);
}

static int
StartWatching(Tcl_Interp* interp, struct curlMultiObjData* multi)
{
    CURLMcode code;
    TclCurl_MultiStopAuto(multi);
    multi->async = (struct TclCurlAsync*)Tcl_Alloc(sizeof(*multi->async));
    memset(multi->async, 0, sizeof(*multi->async));
    Tcl_InitHashTable(&multi->async->sockets, TCL_ONE_WORD_KEYS);

    code = curl_multi_setopt(multi->mcurl, CURLMOPT_SOCKETDATA, multi);
    if (!code) code = curl_multi_setopt(multi->mcurl, CURLMOPT_TIMERDATA, multi);
    if (!code) code = curl_multi_setopt(multi->mcurl, CURLMOPT_SOCKETFUNCTION,
            TclCurl_AsyncSocket);
    if (!code) code = curl_multi_setopt(multi->mcurl, CURLMOPT_TIMERFUNCTION, SetTimer);
    if (code != CURLM_OK) {
        TclCurl_AsyncStop(multi);
        Tcl_SetObjResult(interp, Tcl_NewStringObj(curl_multi_strerror(code), -1));
        return TCL_ERROR;
    }
    return TCL_OK;
}
#endif

/* A nested update/vwait may have observed readiness during a callback. */
void
TclCurl_AsyncResume(struct curlMultiObjData* multi)
{
#ifndef _WIN32
    if (multi->async->filesSuspended) TclCurl_AsyncResumeFiles(multi);
    if (multi->async->timeoutPending) SetTimer(multi->mcurl, 0, multi);
#endif
}

void
TclCurl_AsyncStop(struct curlMultiObjData* multi)
{
#ifndef _WIN32
    if (!multi->async) return;
    if (!multi->async->failed) StopWatching(multi);
    if (multi->async->completionProc) Tcl_DecrRefCount(multi->async->completionProc);
    Tcl_DeleteHashTable(&multi->async->sockets);
    Tcl_Free((char*)multi->async);
    multi->async = NULL;
#endif
}

/* Configure the driver before attaching handles. Changing it mid-transfer
 * would miss the initial socket and timeout requests from libcurl. */
int
TclCurl_AsyncConfigure(Tcl_Interp* interp, struct curlMultiObjData* multi,
        CURLMoption option, int index, Tcl_Obj* value)
{
    int enabled;
    (void)option;
    if (index == TCLCURL_MULTI_CONFIG_COMPLETIONPROC) {
        if (!multi->async || multi->handleListFirst) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj(
                    "set -completionproc on an empty multi handle with -eventloop enabled", -1));
            return TCL_ERROR;
        }
        return TclCurl_SetCallbackPrefix(interp, &multi->async->completionProc, value);
    }
    if (Tcl_GetBooleanFromObj(interp, value, &enabled) != TCL_OK) return TCL_ERROR;
    if (enabled == (multi->async != NULL)) return TCL_OK;
    if (multi->handleListFirst) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj(
                "remove all easy handles before changing -eventloop", -1));
        return TCL_ERROR;
    }
    if (!enabled) {
        TclCurl_AsyncStop(multi);
        return TCL_OK;
    }
#ifdef _WIN32
    Tcl_SetObjResult(interp, Tcl_NewStringObj("-eventloop requires a Unix notifier", -1));
    return TCL_ERROR;
#else
    return StartWatching(interp, multi);
#endif
}

/* Reserved until cancellation can deliver a distinct terminal result. */
int
TclCurl_AsyncCancel(Tcl_Interp* interp, struct curlMultiObjData* multi, Tcl_Obj* easy)
{
    (void)multi;
    (void)easy;
    Tcl_SetObjResult(interp, Tcl_NewStringObj("cancel is not implemented yet", -1));
    return TCL_ERROR;
}
