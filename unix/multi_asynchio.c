/* Unix adapter for the Tcl file notifier. Libcurl owns all socket I/O.
 * SPDX-License-Identifier: TCL
 */
#include "../generic/multi_asynchio.h"
#include <stdint.h>

typedef struct {
    struct curlMultiObjData* multi;
    curl_socket_t fd;
    int mask;
} SocketWatch;

/* Tcl -> libcurl. A nested event loop must not re-enter libcurl or spin
 * on a ready descriptor while an outer callback still owns the multi. */
static void
SocketReady(ClientData clientData, int mask)
{
    SocketWatch* watch = clientData;
    struct curlMultiObjData* multi = watch->multi;
    int events = 0;

    if (multi->busy || multi->deletePending) {
        Tcl_DeleteFileHandler(watch->fd);
        multi->async->filesSuspended = 1;
        return;
    }
    if (mask & TCL_READABLE) events |= CURL_CSELECT_IN;
    if (mask & TCL_WRITABLE) events |= CURL_CSELECT_OUT;
    if (mask & TCL_EXCEPTION) events |= CURL_CSELECT_ERR;
    TclCurl_AsyncAction(multi, watch->fd, events);
    /* The action may already have removed this watch. */
}

/* Libcurl -> Tcl. Each request replaces the descriptor's previous mask. */
int
TclCurl_AsyncSocket(CURL* easy, curl_socket_t fd, int what, void* clientData,
        void* socketData)
{
    struct curlMultiObjData* multi = clientData;
    Tcl_HashTable* sockets = &multi->async->sockets;
    const char* key = (const char*)(intptr_t)fd;
    Tcl_HashEntry* entry;
    SocketWatch* watch;
    int created, mask = TCL_EXCEPTION;
    (void)easy;
    (void)socketData;

    if (what == CURL_POLL_REMOVE || what == CURL_POLL_NONE || multi->deletePending) {
        entry = Tcl_FindHashEntry(sockets, key);
        if (entry) {
            Tcl_DeleteFileHandler(fd);
            Tcl_Free((char*)Tcl_GetHashValue(entry));
            Tcl_DeleteHashEntry(entry);
        }
        return 0;
    }
    if (what & CURL_POLL_IN) mask |= TCL_READABLE;
    if (what & CURL_POLL_OUT) mask |= TCL_WRITABLE;
    entry = Tcl_CreateHashEntry(sockets, key, &created);
    if (created) {
        watch = (SocketWatch*)Tcl_Alloc(sizeof(*watch));
        watch->multi = multi;
        watch->fd = fd;
        Tcl_SetHashValue(entry, watch);
    } else {
        watch = Tcl_GetHashValue(entry);
    }
    watch->mask = mask;
    Tcl_CreateFileHandler(fd, mask, SocketReady, watch);
    return 0;
}

void
TclCurl_AsyncResumeFiles(struct curlMultiObjData* multi)
{
    Tcl_HashSearch search;
    Tcl_HashEntry* entry;
    multi->async->filesSuspended = 0;
    for (entry = Tcl_FirstHashEntry(&multi->async->sockets, &search);
            entry; entry = Tcl_NextHashEntry(&search)) {
        SocketWatch* watch = Tcl_GetHashValue(entry);
        Tcl_CreateFileHandler(watch->fd, watch->mask, SocketReady, watch);
    }
}

void
TclCurl_AsyncDeleteFiles(struct curlMultiObjData* multi)
{
    Tcl_HashSearch search;
    Tcl_HashEntry* entry;
    for (entry = Tcl_FirstHashEntry(&multi->async->sockets, &search);
            entry; entry = Tcl_NextHashEntry(&search)) {
        SocketWatch* watch = Tcl_GetHashValue(entry);
        Tcl_DeleteFileHandler(watch->fd);
        Tcl_Free((char*)watch);
    }
}
