/* Internal interface between the multi command and Tcl's notifier.
 * SPDX-License-Identifier: TCL
 */
#ifndef TCLCURL_MULTI_ASYNCHIO_H
#define TCLCURL_MULTI_ASYNCHIO_H

#include "multi.h"

/* One timer per multi handle. A single socket may serve several transfers. */
struct TclCurlAsync {
    Tcl_TimerToken timer;
    Tcl_Obj* completionProc;
    int timeoutPending;
    int failed;
    Tcl_HashTable sockets;
    int filesSuspended;
};

int TclCurl_AsyncConfigure(Tcl_Interp*, struct curlMultiObjData*, CURLMoption, int, Tcl_Obj*);
int TclCurl_AsyncCancel(Tcl_Interp*, struct curlMultiObjData*, Tcl_Obj*);
void TclCurl_AsyncStop(struct curlMultiObjData*);
void TclCurl_AsyncResume(struct curlMultiObjData*);
void TclCurl_MultiDriveDone(struct curlMultiObjData*);
void TclCurl_MultiDeliver(struct curlMultiObjData*);
void TclCurl_MultiStopAuto(struct curlMultiObjData*);

#ifndef _WIN32
void TclCurl_AsyncAction(struct curlMultiObjData*, curl_socket_t, int);
int TclCurl_AsyncSocket(CURL*, curl_socket_t, int, void*, void*);
void TclCurl_AsyncResumeFiles(struct curlMultiObjData*);
void TclCurl_AsyncDeleteFiles(struct curlMultiObjData*);
#endif

#endif
