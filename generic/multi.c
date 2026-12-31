/*
 * multi.c --
 *
 * Implementation of the part of the TclCurl extension that deals with libcurl's
 * 'multi' interface.
 *
 * Copyright (c)2002-2011 Andres Garcia Garcia.
 *
 * See the file "license.terms" for information on usage and redistribution
 * of this file, and for a DISCLAIMER OF ALL WARRANTIES.
 *
 */

#include "multi.h"
#include "multi_asynchio.h"
#include "curl_mime.h"

const static char* multiCommandTable[TCLCURL_MULTI_CMD_COUNT + 1] = {
#define TCLCURL_MULTI_COMMAND_TABLE_ENTRY(name, label, proc) [name] = label,
    TCLCURL_MULTI_COMMAND_LIST(TCLCURL_MULTI_COMMAND_TABLE_ENTRY)
#undef TCLCURL_MULTI_COMMAND_TABLE_ENTRY
    NULL
};

const static char* multiConfigTable[TCLCURL_MULTI_CONFIG_COUNT + 1] = {
#define TCLCURL_MULTI_CONFIG_TABLE_ENTRY(name, label, opt, proc) [name] = label,
    TCLCURL_MULTI_CONFIG_LIST(TCLCURL_MULTI_CONFIG_TABLE_ENTRY)
#undef TCLCURL_MULTI_CONFIG_TABLE_ENTRY
    NULL
};

#ifndef _WIN32
#include <sys/time.h>
#endif

#define TCLCURL_MULTI_ARGS (Tcl_Interp* interp, \
        struct curlMultiObjData* curlMultiData, int objc, \
        Tcl_Obj* const objv[])

typedef int (*TclCurlMultiCommandProc) TCLCURL_MULTI_ARGS;

typedef int (*TclCurlMultiConfigProc)(Tcl_Interp* interp,
                struct curlMultiObjData* multi, CURLMoption opt, int tableIndex,
                Tcl_Obj* tclObj);

struct TclCurlMultiConfigDispatch {
    CURLMoption             option;
    TclCurlMultiConfigProc  proc;
};

#define TCLCURL_MULTI_DISPATCH(f) static int TclCurl_MultiDispatch ## f TCLCURL_MULTI_ARGS

#define TCLCURL_MULTI_COMMAND_DECLARE(name, label, proc) \
    static int proc TCLCURL_MULTI_ARGS;
TCLCURL_MULTI_COMMAND_LIST(TCLCURL_MULTI_COMMAND_DECLARE)
#undef TCLCURL_MULTI_COMMAND_DECLARE

static const TclCurlMultiCommandProc multiCommandDispatch[TCLCURL_MULTI_CMD_COUNT] = {
#define TCLCURL_MULTI_COMMAND_DISPATCH_ENTRY(name, label, proc) [name] = proc,
    TCLCURL_MULTI_COMMAND_LIST(TCLCURL_MULTI_COMMAND_DISPATCH_ENTRY)
#undef TCLCURL_MULTI_COMMAND_DISPATCH_ENTRY
};

static const struct TclCurlMultiConfigDispatch multiConfigDispatch[TCLCURL_MULTI_CONFIG_COUNT] = {
#define TCLCURL_MULTI_CONFIG_DISPATCH_ENTRY(name, label, opt, proc) [name] = { opt, proc },
    TCLCURL_MULTI_CONFIG_LIST(TCLCURL_MULTI_CONFIG_DISPATCH_ENTRY)
#undef TCLCURL_MULTI_CONFIG_DISPATCH_ENTRY
};

/*
 *----------------------------------------------------------------------
 *
 * Tclcurl_MultiInit --
 *
 *	This procedure initializes the 'multi' part of the package
 *
 * Results:
 *	A standard Tcl result.
 *
 *----------------------------------------------------------------------
 */

int
Tclcurl_MultiInit (Tcl_Interp* interp) {

    Tcl_CreateObjCommand (interp,"::curl::multiinit",curlInitMultiObjCmd,
                         (ClientData)NULL,(Tcl_CmdDeleteProc *)NULL);

    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlCreateMultiObjCmd --
 *
 *	Looks for the first free handle (mcurl1, mcurl2,...) and creates a
 *	Tcl command for it.
 *
 * Results:
 *  A string with the name of the handle, don't forget to free it.
 *
 * Side effects:
 *	See the user documentation.
 *
 *----------------------------------------------------------------------
 */

char*
curlCreateMultiObjCmd (Tcl_Interp* interp,struct curlMultiObjData* curlMultiData) {
    char*                handleName;
    int                 i;
    Tcl_CmdInfo         info;
    Tcl_Command         tcl_cmd_token;

    /* We try with mcurl1, if it already exists with mcurl2, ... */
    handleName=(char *)Tcl_Alloc(10);
    for (i=1;;i++) {
        sprintf(handleName,"mcurl%d",i);
        if (!Tcl_GetCommandInfo(interp,handleName,&info)) {
            tcl_cmd_token = Tcl_CreateObjCommand(interp,handleName,curlMultiObjCmd,
                                            (ClientData)curlMultiData,
                                            (Tcl_CmdDeleteProc *)curlMultiDeleteCmd);
            break;
        }
    }

    curlMultiData->tcl_cmd_token = tcl_cmd_token;
    return handleName;
}

/*
 *----------------------------------------------------------------------
 *
 * curlInitMultiObjCmd --
 *
 *	This procedure is invoked to process the "curl::multiInit" Tcl command.
 *	See the user documentation for details on what it does.
 *
 * Results:
 *	A standard Tcl result.
 *
 * Side effects:
 *	See the user documentation.
 *
 *----------------------------------------------------------------------
 */

int
curlInitMultiObjCmd (ClientData clientData, Tcl_Interp* interp, int objc,Tcl_Obj* const objv[])
{
    Tcl_Obj*                 result;
    struct curlMultiObjData* curlMultiData;
    char*                    multiHandleName;

    curlMultiData = (struct curlMultiObjData *)Tcl_Alloc(sizeof(struct curlMultiObjData));
    if (curlMultiData == NULL) {
        result=Tcl_NewStringObj("Couldn't allocate memory",-1);
        Tcl_SetObjResult(interp,result); 
        return TCL_ERROR;
    }

    memset(curlMultiData,0,sizeof(struct curlMultiObjData));
    curlMultiData->interp=interp;

    curlMultiData->mcurl=curl_multi_init();

    if (curlMultiData->mcurl==NULL) {
        result=Tcl_NewStringObj("Couldn't open curl multi handle",-1);
        Tcl_SetObjResult(interp,result); 
        return TCL_ERROR;
    }

    multiHandleName=curlCreateMultiObjCmd(interp,curlMultiData);

    result=Tcl_NewStringObj(multiHandleName,-1);
    Tcl_SetObjResult(interp,result);
    Tcl_Free(multiHandleName);

    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlMultiObjCmd --
 *
 *	This procedure is invoked to process the "multi curl" commands.
 *	See the user documentation for details on what it does.
 *
 * Results:
 *	A standard Tcl result.
 *
 * Side effects:
 *	See the user documentation.
 *
 *----------------------------------------------------------------------
 */
int
curlMultiObjCmd (ClientData clientData, Tcl_Interp* interp,
    int objc,Tcl_Obj* const objv[]) {

    struct curlMultiObjData*    curlMultiData=(struct curlMultiObjData *)clientData;
    int                         tableIndex;

    if (objc<2) {
        Tcl_WrongNumArgs(interp,1,objv,"option arg ?arg?");
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], multiCommandTable, "option",
            TCL_EXACT,&tableIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    if (curlMultiData->busy || curlMultiData->deletePending) {
        Tcl_SetObjResult(interp,Tcl_NewStringObj("multi handle is busy",-1));
        return TCL_ERROR;
    }
    if (tableIndex == TCLCURL_MULTI_CMD_ADDHANDLE && curlMultiData->async &&
            curlMultiData->async->failed) {
        Tcl_SetObjResult(interp,Tcl_NewStringObj("event loop failed, recreate the multi handle",-1));
        return TCL_ERROR;
    }
    if (curlMultiData->async && (tableIndex == TCLCURL_MULTI_CMD_PERFORM ||
            tableIndex == TCLCURL_MULTI_CMD_ACTIVE || tableIndex == TCLCURL_MULTI_CMD_AUTO)) {
        Tcl_SetObjResult(interp,Tcl_ObjPrintf("%s is unavailable with -eventloop enabled",
                multiCommandTable[tableIndex]));
        return TCL_ERROR;
    }
    if ((tableIndex == TCLCURL_MULTI_CMD_ADDHANDLE ||
            tableIndex == TCLCURL_MULTI_CMD_CANCEL ||
            tableIndex == TCLCURL_MULTI_CMD_REMOVEHANDLE) && objc != 3) {
        Tcl_WrongNumArgs(interp,2,objv,"easyHandle");
        return TCL_ERROR;
    }
    Tcl_Preserve(curlMultiData);
    int result = multiCommandDispatch[tableIndex](interp,curlMultiData,objc,objv);
    Tcl_Release(curlMultiData);
    return result;
}

/* The queue has one consumer. While handles are attached, either all
 * transfers have a completion prefix or the script reads getinfo. */
static Tcl_Obj*
CompletionPrefix(struct curlMultiObjData* multi, struct curlObjData* easy)
{
    if (easy && easy->callbacks && easy->callbacks->completionProc)
        return easy->callbacks->completionProc;
    return multi->async ? multi->async->completionProc : NULL;
}

static int
UsesCallbacks(struct curlMultiObjData* multi)
{
    struct easyHandleList* first = multi->handleListFirst;
    return multi->async && CompletionPrefix(multi, first ? first->data : NULL) != NULL;
}

TCLCURL_MULTI_DISPATCH(AddHandle)
{
    CURLMcode errorCode;

    errorCode=curlAddMultiHandle(interp,curlMultiData,objv[2]);
    return curlReturnCURLMcode(interp,errorCode);
}

TCLCURL_MULTI_DISPATCH(RemoveHandle)
{
    CURLMcode errorCode;

    errorCode=curlRemoveMultiHandle(interp,curlMultiData,objv[2]);
    return curlReturnCURLMcode(interp,errorCode);
}

TCLCURL_MULTI_DISPATCH(Cancel)
{
    return TclCurl_AsyncCancel(interp,curlMultiData,objv[2]);
}

TCLCURL_MULTI_DISPATCH(Perform)
{
    return curlMultiPerform(interp,curlMultiData);
}

TCLCURL_MULTI_DISPATCH(Cleanup)
{
    Tcl_DeleteCommandFromToken(interp,curlMultiData->tcl_cmd_token);
    return TCL_OK;
}

TCLCURL_MULTI_DISPATCH(GetInfo)
{
    if (UsesCallbacks(curlMultiData)) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj(
                "getinfo is unavailable with -completionproc enabled", -1));
        return TCL_ERROR;
    }
    curlMultiGetInfo(interp,curlMultiData);
    return TCL_OK;
}

TCLCURL_MULTI_DISPATCH(Active)
{
    curlMultiActiveTransfers(interp,curlMultiData);
    return TCL_OK;
}

TCLCURL_MULTI_DISPATCH(Auto)
{
    curlMultiAutoTransfer(interp,curlMultiData,objc,objv);
    return TCL_OK;
}

TCLCURL_MULTI_DISPATCH(Configure)
{
    return curlMultiConfigTransfer(interp,curlMultiData,objc,objv);
}

#undef TCLCURL_MULTI_DISPATCH
#undef TCLCURL_MULTI_ARGS

/*
 *----------------------------------------------------------------------
 *
 * curlAddMultiHandle --
 *
 *	Adds an 'easy' curl handle to the stack of a 'multi' handle.
 *
 *  Parameter:
 *      interp: Pointer to the interpreter we are using.
 *      curlMultiHandle: The handle into which we will add the easy one.
 *      objvPtr: The Tcl object with the name of the easy handle.
 *
 * Results:
 *  '0' all went well.
 *  'non-zero' in case of error.
 *----------------------------------------------------------------------
 */
CURLMcode
curlAddMultiHandle(Tcl_Interp* interp,struct curlMultiObjData* curlMultiData,Tcl_Obj* objvPtr) {

    struct curlObjData*        curlDataPtr;
    CURLMcode                  errorCode;

    curlDataPtr=curlGetEasyHandle(interp,objvPtr);
    if (curlDataPtr == NULL) return CURLM_BAD_EASY_HANDLE;
    if (curlDataPtr->state != TCLCURL_IDLE || curlDataPtr->multiOwner != NULL)
        return CURLM_ADDED_ALREADY;
    if (curlMultiData->async && curlMultiData->handleListFirst &&
            UsesCallbacks(curlMultiData) != (CompletionPrefix(curlMultiData, curlDataPtr) != NULL)) {
        return CURLM_BAD_FUNCTION_ARGUMENT;
    }

    curlDataPtr->state = TCLCURL_PREPARING;
    if (curlOpenFiles(interp,curlDataPtr) || TclCurl_SetPostData(interp,curlDataPtr)) {
        curlCloseFiles(curlDataPtr);
        TclCurl_ResetPostData(curlDataPtr);
        curlDataPtr->state = TCLCURL_IDLE;
        return CURLM_INTERNAL_ERROR;
    }
    errorCode=curl_multi_add_handle(curlMultiData->mcurl,curlDataPtr->curl);
    if (errorCode == CURLM_OK) {
        curlDataPtr->multiOwner = curlMultiData;
        curlDataPtr->state = TCLCURL_MULTI_ATTACHED;
        Tcl_Preserve(curlDataPtr);
        curlEasyHandleListAdd(curlMultiData,curlDataPtr,Tcl_GetString(objvPtr));
    } else {
        curlCloseFiles(curlDataPtr);
        TclCurl_ResetPostData(curlDataPtr);
        curlDataPtr->state = TCLCURL_IDLE;
    }

    return errorCode;
}

/*
 *----------------------------------------------------------------------
 *
 * curlRemoveMultiHandle --
 *
 *	Removes an 'easy' curl handle to the stack of a 'multi' handle.
 *
 *  Parameter:
 *      interp: Pointer to the interpreter we are using.
 *      curlMultiHandle: The handle into which we will add the easy one.
 *      objvPtr: The Tcl object with the name of the easy handle.
 *
 * Results:
 *  '0' all went well.
 *  'non-zero' in case of error.
 *----------------------------------------------------------------------
 */
CURLMcode
curlRemoveMultiHandle(Tcl_Interp* interp,struct curlMultiObjData* curlMultiData
        ,Tcl_Obj* objvPtr) {
    struct curlObjData*        curlDataPtr;
    CURLMcode                  errorCode;

    curlDataPtr=curlGetEasyHandle(interp,objvPtr);
    if (curlDataPtr == NULL || curlDataPtr->multiOwner != curlMultiData)
        return CURLM_BAD_EASY_HANDLE;
    Tcl_Preserve(curlDataPtr);
    errorCode = TclCurl_MultiDetach(curlDataPtr);
    if (errorCode == CURLM_OK && curlDataPtr->body) {
        curlSetBodyVarName(interp,curlDataPtr);
    }
    Tcl_Release(curlDataPtr);

    return errorCode;
}

/* Membership and its preservation reference change only after removal succeeds. */
CURLMcode
TclCurl_MultiDetach(struct curlObjData* data) {
    struct curlMultiObjData* multi = data->multiOwner;
    CURLMcode code;
    if (multi == NULL) return CURLM_BAD_EASY_HANDLE;
    code = curl_multi_remove_handle(multi->mcurl,data->curl);
    if (code != CURLM_OK) return code;
    curlEasyHandleListRemove(multi,data->curl);
    data->multiOwner = NULL;
    curlCloseFiles(data);
    TclCurl_ResetPostData(data);
    data->state = TCLCURL_IDLE;
    Tcl_Release(data);
    return CURLM_OK;
}

void
TclCurl_MultiReap(struct curlMultiObjData* multi) {
    struct easyHandleList* entry = multi->handleListFirst;
    int wasBusy = multi->busy;
    /* Easy cleanup may itself invoke callbacks: keep list mutations deferred. */
    multi->busy = 1;
    while (entry != NULL) {
        struct easyHandleList* next = entry->next;
        if (entry->data->deletePending) TclCurl_MultiDetach(entry->data);
        entry = next;
    }
    multi->busy = wasBusy;
    if (multi->async && !wasBusy && !multi->deletePending)
        TclCurl_AsyncResume(multi);
}

/* Shared by the manual, legacy auto and socket-action paths. */
void
TclCurl_MultiDriveDone(struct curlMultiObjData* multi) {
    struct easyHandleList *entry;
    for (entry = multi->handleListFirst; entry; entry = entry->next)
        TclCurl_MimeReportError(entry->data);
    multi->busy = 0;
    TclCurl_MultiReap(multi);
}

static CURLMcode
curlMultiDrive(struct curlMultiObjData* multi) {
    CURLMcode code;
    multi->busy = 1;
    do {
        code = curl_multi_perform(multi->mcurl,&multi->runningTransfers);
    } while (code == CURLM_CALL_MULTI_PERFORM);
    TclCurl_MultiDriveDone(multi);
    return code;
}

/*
 *----------------------------------------------------------------------
 *
 * curlMultiPerform --
 *
 *	Invokes the 'curl_multi_perform' function to update the current
 *  transfers.
 *
 *  Parameter:
 *      interp: Pointer to the interpreter we are using.
 *      curlMultiHandle: The handle of the transfer to update.
 *      objvPtr: The Tcl object with the name of the easy handle.
 *
 * Results:
        Usual Tcl result.
 *----------------------------------------------------------------------
 */
int
curlMultiPerform(Tcl_Interp* interp,struct curlMultiObjData* curlMultiData) {

    CURLMcode        errorCode;
    int              runningTransfers;

    errorCode = curlMultiDrive(curlMultiData);
    runningTransfers = curlMultiData->runningTransfers;

    if (errorCode==0) {
        curlReturnCURLMcode(interp,runningTransfers);
        return TCL_OK;
    }

    curlReturnCURLMcode(interp,errorCode);

    return TCL_ERROR;
}

/*
 *----------------------------------------------------------------------
 *
 * curlMultiDeleteCmd --
 *
 *	This procedure is invoked when curl multi handle is deleted.
 *	See the user documentation for details on what it does.
 *
 * Results:
 *	A standard Tcl result.
 *
 * Side effects:
 *	Cleans the curl handle and frees the memory.
 *
 *----------------------------------------------------------------------
 */
static int
curlDeleteQueuedEvent(Tcl_Event* event, ClientData clientData) {
    return event->proc == curlEventProc &&
        ((struct curlEvent *)event)->curlMultiData == clientData;
}

void
TclCurl_MultiStopAuto(struct curlMultiObjData* multi) {
    Tcl_DeleteEventSource(curlEventSetup,curlEventCheck,multi);
    Tcl_DeleteEvents(curlDeleteQueuedEvent,multi);
}

static void
#if TCL_MAJOR_VERSION >= 9
curlMultiDestroyData(void* memory) {
#else
curlMultiDestroyData(char* memory) {
#endif
    struct curlMultiObjData* multi = (struct curlMultiObjData *)memory;
    multi->busy = 1;
    TclCurl_AsyncStop(multi);
    while (multi->handleListFirst != NULL) {
        struct curlObjData* data = multi->handleListFirst->data;
        if (TclCurl_MultiDetach(data) != CURLM_OK) {
            /* Keep references valid until libcurl itself has been destroyed. */
            curl_multi_cleanup(multi->mcurl);
            multi->mcurl = NULL;
            while (multi->handleListFirst != NULL) {
                data = multi->handleListFirst->data;
                curlEasyHandleListRemove(multi,data->curl);
                data->multiOwner = NULL;
                curlCloseFiles(data);
                TclCurl_ResetPostData(data);
                data->state = TCLCURL_IDLE;
                Tcl_Release(data);
            }
            break;
        }
    }
    curlMultiFreeSpace(multi);
}

int
curlMultiDeleteCmd(ClientData clientData) {
    struct curlMultiObjData* multi = (struct curlMultiObjData *)clientData;
    multi->deletePending = 1;
    multi->tcl_cmd_token = NULL;
    TclCurl_MultiStopAuto(multi);
    Tcl_EventuallyFree(multi,curlMultiDestroyData);
    return TCL_OK;
}

static struct curlObjData*
FindEasy(struct curlMultiObjData* multi, CURL* handle)
{
    struct easyHandleList* entry;
    for (entry = multi->handleListFirst; entry; entry = entry->next) {
        if (entry->curl == handle) return entry->data;
    }
    return NULL;
}

/* Publishing the error may run variable traces that delete commands. */
static void
PublishReadError(Tcl_Interp* interp, struct curlObjData* data)
{
    if (data && data->postData && data->postData->readError && data->errorBuffer) {
        Tcl_SetVar(interp, data->errorBuffer->varName,
                data->errorBuffer->buffer, TCL_GLOBAL_ONLY);
    }
}

/* Use the short names returned by init for global commands, but preserve
 * the namespace of commands renamed by the application. */
static Tcl_Obj*
HandleName(Tcl_Interp* interp, Tcl_Command token)
{
    Tcl_CmdInfo info;
    if (Tcl_GetCommandInfoFromToken(token, &info) &&
            info.namespacePtr == Tcl_GetGlobalNamespace(interp)) {
        return Tcl_NewStringObj(Tcl_GetCommandName(interp, token), -1);
    }
    Tcl_Obj* full = Tcl_NewObj();
    Tcl_GetCommandFullName(interp, token, full);
    return full;
}

/* The notifier holds references to the multi and interpreter. Consume one
 * result at a time: the callback may remove, reuse or destroy any handle. */
void
TclCurl_MultiDeliver(struct curlMultiObjData* multi)
{
    Tcl_Interp* interp = multi->interp;
    while (!multi->deletePending && !Tcl_InterpDeleted(interp) && UsesCallbacks(multi)) {
        int left;
        CURLMsg* msg = curl_multi_info_read(multi->mcurl, &left);
        if (!msg) break;
        if (msg->msg != CURLMSG_DONE) continue;
        struct curlObjData* easy = FindEasy(multi, msg->easy_handle);
        if (!easy) continue;
        CURLcode result = msg->data.result;
        Tcl_Obj* cmd = Tcl_DuplicateObj(CompletionPrefix(multi, easy));
        Tcl_IncrRefCount(cmd);
        Tcl_Preserve(easy);
        if (result != CURLE_OK) PublishReadError(interp, easy);
        if (!multi->deletePending && !Tcl_InterpDeleted(interp) && easy->multiOwner == multi) {
            Tcl_ListObjAppendElement(interp, cmd, HandleName(interp, multi->tcl_cmd_token));
            Tcl_ListObjAppendElement(interp, cmd, HandleName(interp, easy->tcl_cmd_token));
            Tcl_ListObjAppendElement(interp, cmd, Tcl_NewIntObj(result));
            int code = Tcl_EvalObjEx(interp, cmd, TCL_EVAL_GLOBAL);
            if (code != TCL_OK) Tcl_BackgroundException(interp, code);
        }
        Tcl_Release(easy);
        Tcl_DecrRefCount(cmd);
    }
}

/*
 *----------------------------------------------------------------------
 *
 * curlGetMultiInfo --
 *    Invokes the curl_multi_info_read function in libcurl to get
 *    some info about the transfer, like if they are done and
 *    things like that.
 *
 * Parameter:
 *    interp: The Tcl interpreter we are using, mainly to report errors.
 *    curlMultiHandlePtr: Pointer to the multi handle of the transfer.
 *
 * Results:
 *    Standard Tcl codes. The Tcl command will return a list with the
 *    name of the Tcl command and other info.
 *----------------------------------------------------------------------
 */
int
curlMultiGetInfo(Tcl_Interp* interp,struct curlMultiObjData* curlMultiData) {
    struct CURLMsg*        multiInfo;
    int                    msgLeft;
    Tcl_Obj*               resultPtr;

    multiInfo=curl_multi_info_read(curlMultiData->mcurl, &msgLeft);
    resultPtr=Tcl_NewListObj(0,(Tcl_Obj **)NULL); 
    if (multiInfo==NULL) {
        Tcl_ListObjAppendElement(interp,resultPtr,Tcl_NewStringObj("",-1));
        Tcl_ListObjAppendElement(interp,resultPtr,Tcl_NewIntObj(0));
        Tcl_ListObjAppendElement(interp,resultPtr,Tcl_NewIntObj(0));
        Tcl_ListObjAppendElement(interp,resultPtr,Tcl_NewIntObj(0));
    } else {
        Tcl_ListObjAppendElement(interp,resultPtr,
            Tcl_NewStringObj(curlGetEasyName(curlMultiData,multiInfo->easy_handle),-1));
        Tcl_ListObjAppendElement(interp,resultPtr,Tcl_NewIntObj(multiInfo->msg));
        Tcl_ListObjAppendElement(interp,resultPtr,Tcl_NewIntObj(multiInfo->data.result));
        Tcl_ListObjAppendElement(interp,resultPtr,Tcl_NewIntObj(msgLeft));
    }
    if (multiInfo && multiInfo->data.result != CURLE_OK) {
        PublishReadError(interp, FindEasy(curlMultiData, multiInfo->easy_handle));
    }
    Tcl_SetObjResult(interp,resultPtr); 

    return TCL_OK;            
}

/*
 *----------------------------------------------------------------------
 *
 * curlMultiActiveTransfers --
 *    This function is used to know whether a connection is ready to
 *    transfer data. This code has been copied almost verbatim from
 *    libcurl's examples.
 *
 * Parameter:
 *    multiHandlePtr: Pointer to the multi handle of the transfer.
 *
 * Results:
 *    
 *----------------------------------------------------------------------
 */
int
curlMultiGetActiveTransfers( struct curlMultiObjData* curlMultiData) {
    struct timeval  timeout;
    int             selectCode;
    int             maxfd;

    FD_ZERO(&(curlMultiData->fdread));
    FD_ZERO(&(curlMultiData->fdwrite));
    FD_ZERO(&(curlMultiData->fdexcep));

    /* set a suitable timeout to play around with */
    timeout.tv_sec  = 1;
    timeout.tv_usec = 0;

    /* get file descriptors from the transfers */
    curl_multi_fdset(curlMultiData->mcurl,
                     &(curlMultiData->fdread),
                     &(curlMultiData->fdwrite),
                     &(curlMultiData->fdexcep), &maxfd);

    selectCode = select(maxfd+1, &(curlMultiData->fdread),
                        &(curlMultiData->fdwrite), &(curlMultiData->fdexcep),
                        &timeout);

    return selectCode;
}

/*
 *----------------------------------------------------------------------
 *
 * curlMultiActiveTransfers --
 *    Implements the Tcl 'active', it queries the multi handle to know
 *    if any of the connections are ready to transfer data.
 *
 * Parameter:
 *    interp: The Tcl interpreter we are using, mainly to report errors.
 *    curlMultiHandlePtr: Pointer to the multi handle of the transfer.
 *
 * Results:
 *    Standard Tcl codes. The Tcl command will return the number of
 *    transfers.
 *----------------------------------------------------------------------
 */
int
curlMultiActiveTransfers(Tcl_Interp* interp, struct curlMultiObjData* curlMultiData) {
    int             selectCode;
    Tcl_Obj*        resultPtr;

    if (curlMultiData->busy || curlMultiData->deletePending) return TCL_ERROR;
    selectCode = curlMultiGetActiveTransfers(curlMultiData);

    if (selectCode==-1) {
        return TCL_ERROR;
    }

    resultPtr=Tcl_NewIntObj(selectCode);
    Tcl_SetObjResult(interp,resultPtr);
    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlGetEasyHandle --
 *
 *	Given the name of an easy curl handle (curl1,...), in a Tcl object
 *  this function  will return the pointer the 'internal' libcurl handle.
 *
 * Parameter:
 *  The Tcl object with the name.
 *
 * Results:
 *  The pointer to the libcurl handle
 *----------------------------------------------------------------------
 */
struct curlObjData*
curlGetEasyHandle(Tcl_Interp* interp,Tcl_Obj* nameObjPtr) {

    Tcl_CmdInfo info;
    if (!Tcl_GetCommandInfo(interp,Tcl_GetString(nameObjPtr),&info) ||
            info.objProc != curlObjCmd) {
        Tcl_SetObjResult(interp,Tcl_NewStringObj("expected a TclCurl easy handle",-1));
        return NULL;
    }
    return (struct curlObjData *)info.objClientData;
}

/*
 *----------------------------------------------------------------------
 *
 * curlMultiFreeSpace --
 *
 *	Frees the space taken by a curlMultiObjData struct.
 *
 *  Parameter:
 *      interp: Pointer to the interpreter we are using.
 *      curlMultiHandle: the curl handle for which the option is set.
 *      objc and objv: The usual in Tcl.
 *
 * Results:
 *  A standard Tcl result.
 *----------------------------------------------------------------------
 */
void
curlMultiFreeSpace(struct curlMultiObjData* curlMultiData) {

    if (curlMultiData->mcurl != NULL) curl_multi_cleanup(curlMultiData->mcurl);

    Tcl_Free(curlMultiData->postCommand);
    Tcl_Free((char *)curlMultiData);
}

/*
 *----------------------------------------------------------------------
 *
 * curlEasyHandleListAdd
 *	Adds an easy handle to the list of handles in a multiHandle.
 *
 *  Parameter:
 *      multiDataPtr: Pointer to the struct of the multi handle.
 *      easyHandle: The easy handle to add to the list.
 *
 * Results:
 *----------------------------------------------------------------------
 */
void
curlEasyHandleListAdd(struct curlMultiObjData* multiDataPtr,struct curlObjData* data,char* name) {
    struct easyHandleList*    easyHandleListPtr;

    easyHandleListPtr=(struct easyHandleList *)Tcl_Alloc(sizeof(struct easyHandleList));
    easyHandleListPtr->curl   =data->curl;
    easyHandleListPtr->data   =data;
    easyHandleListPtr->name   =curlstrdup(name);
    easyHandleListPtr->next=NULL;
    if (multiDataPtr->handleListLast==NULL) {
        multiDataPtr->handleListFirst=easyHandleListPtr;
        multiDataPtr->handleListLast =easyHandleListPtr;
    } else {
        multiDataPtr->handleListLast->next=easyHandleListPtr;
        multiDataPtr->handleListLast=easyHandleListPtr;
    }
}

/*
 *----------------------------------------------------------------------
 *
 * curlEasyHandleListRemove
 *	When we remove an easy handle from the multiHandle, this function
 *  will remove said handle from the linked list.
 *
 *  Parameter:
 *      multiDataPtr: Pointer to the struct of the multi handle.
 *      easyHandle: The easy handle to add to the list.
 *
 * Results:
 *----------------------------------------------------------------------
 */
void
curlEasyHandleListRemove(struct curlMultiObjData* multiDataPtr,CURL* easyHandle) {
    struct easyHandleList* listPtr1;
    struct easyHandleList* listPtr2;

    listPtr1=NULL;
    listPtr2=multiDataPtr->handleListFirst;
    while(listPtr2!=NULL) {
        if (listPtr2->curl==easyHandle) {
            if (listPtr1==NULL) {
                multiDataPtr->handleListFirst=listPtr2->next;
            } else {
                listPtr1->next=listPtr2->next;
            }
            if (listPtr2==multiDataPtr->handleListLast) {
                multiDataPtr->handleListLast=listPtr1;
            }
            Tcl_Free(listPtr2->name);
            Tcl_Free((char *)listPtr2);
            break;
        }
        listPtr1=listPtr2;
        listPtr2=listPtr2->next;
    }
}
/*
 *----------------------------------------------------------------------
 *
 * curlGetEasyName
 *
 *	Given the pointer to an easy handle, this function will return
 *  the name of the Tcl command.
 *
 *  Parameter:
 *      multiDataPtr: Multi handle we are using.
 *      easyHandle: The easy handle whose Tcl command we want to know.
 *
 * Results:
 *  A string with the name of the command.
 *----------------------------------------------------------------------
 */
char*
curlGetEasyName(struct curlMultiObjData* multiDataPtr,CURL* easyHandle) {
    struct easyHandleList*    listPtr;

    listPtr=multiDataPtr->handleListFirst;
    while(listPtr!=NULL) {
        if (listPtr->curl==easyHandle) {
            return listPtr->name;
        }
        listPtr=listPtr->next;
    }
    return NULL;
}

/*
 *----------------------------------------------------------------------
 *
 * curlReturnCURLMcode
 *
 *	When one of the command wants to return a CURLMcode, it calls
 *  this function.
 *
 *  Parameter:
 *      interp: Pointer to the interpreter we are using.
 *      errorCode: the value to be returned.
 *
 * Results:
 *  A standard Tcl result.
 *----------------------------------------------------------------------
 */
int
curlReturnCURLMcode (Tcl_Interp* interp,CURLMcode errorCode) {
    Tcl_Obj*        resultPtr;

    resultPtr=Tcl_NewIntObj(errorCode);
    Tcl_SetObjResult(interp,resultPtr);

    if (errorCode>0) {
        return TCL_ERROR;
    }
    return TCL_OK;
}


/*----------------------------------------------------------------------
 *
 * curlMultiAutoTransfer --
 *
 *	Creates the event source that will take care of downloading using
 *  the multi interface driven by Tcl's event loop.
 *
 * Parameters:
 *  The usual Tcl command parameters.
 *
 * Results:
 *	Standard Tcl return code.
 *----------------------------------------------------------------------
 */

int
curlMultiAutoTransfer(Tcl_Interp* interp, struct curlMultiObjData* curlMultiData,
        int objc,Tcl_Obj* const objv[]) {

    TclCurl_MultiStopAuto(curlMultiData);
    if (objc == 4) {
        Tcl_Free(curlMultiData->postCommand);
        curlMultiData->postCommand=curlstrdup(Tcl_GetString(objv[3]));
    }

    Tcl_CreateEventSource((Tcl_EventSetupProc *)curlEventSetup, 
            (Tcl_EventCheckProc *)curlEventCheck, (ClientData *)curlMultiData);

    /* We have to call perform once to boot the transfer, otherwise it seems nothing
       works *shrug* */

    curlMultiDrive(curlMultiData);

    return TCL_OK;
}

/*----------------------------------------------------------------------
 *
 * curlMultiConfigTrasnfer --
 *  This procedure is invoked by the user command 'configure', it reads 
 *  the options passed by the user to configure a multi handle.
 *
 * Parameters:
 *  The usual Tcl command parameters.
 *
 * Results:
 *	Standard Tcl return code.
 *----------------------------------------------------------------------
 */

int
curlMultiConfigTransfer(Tcl_Interp* interp, struct curlMultiObjData* curlMultiData, int objc, Tcl_Obj* const objv[]) {
    int tableIndex;
    int i;
    int j;

    Tcl_Obj*       resultPtr;
    char           errorMsg[500];

    for(i=2,j=3;i<objc;i=i+2,j=j+2) {
        if (Tcl_GetIndexFromObj(interp, objv[i], multiConfigTable, "option", 
                TCL_EXACT, &tableIndex)==TCL_ERROR) {
            return TCL_ERROR;
        }
        if (i==objc-1) {
            snprintf(errorMsg,500,"Empty value for %s",multiConfigTable[tableIndex]);
            resultPtr=Tcl_NewStringObj(errorMsg,-1);
            Tcl_SetObjResult(interp,resultPtr);            
            return TCL_ERROR;
        }
        if (curlMultiSetOpts(interp,curlMultiData,objv[j],tableIndex)==TCL_ERROR) {
            return TCL_ERROR;
        }
    }
    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlMultiSetOpts --
 *
 *	This procedure takes care of setting the transfer options.
 *
 *  Parameter:
 *      interp: Pointer to the interpreter we are using.
 *      curlMultiHandle: the curl handle for which the option is set.
 *      objv: A pointer to the object where the data to set is stored.
 *      tableIndex: The index of the option in the options table.
 *
 * Results:
 *  A standard Tcl result.
 *----------------------------------------------------------------------
 */
int
curlMultiSetOpts(Tcl_Interp* interp, struct curlMultiObjData* curlMultiData,
        Tcl_Obj* const objv,int tableIndex) {

    if (multiConfigDispatch[tableIndex].proc(interp,curlMultiData,
            multiConfigDispatch[tableIndex].option,tableIndex,objv)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * SetMultiOptLong --
 *
 *	Set the curl options that require a long
 *
 *  Parameter:
 *      interp: The interpreter we are working with.
 *      multi: The multi handle being configured.
 *      opt: the option to set
 *      tclObj: The Tcl with the value for the option.
 *
 * Results:
 *  0 if all went well.
 *  1 in case of error.
 *----------------------------------------------------------------------
 */
int
SetMultiOptLong(Tcl_Interp* interp,struct curlMultiObjData* multi,CURLMoption opt,
        int tableIndex,Tcl_Obj* tclObj) {
    long        longNumber;
    char*        parPtr;

    if (Tcl_GetLongFromObj(interp,tclObj,&longNumber)) {
        parPtr=curlstrdup(Tcl_GetString(tclObj));
        curlErrorSetOpt(interp,multiConfigTable,tableIndex,parPtr);
        Tcl_Free(parPtr);
        return 1;
    }
    if (curl_multi_setopt(multi->mcurl,opt,longNumber)) {
        parPtr=curlstrdup(Tcl_GetString(tclObj));
        curlErrorSetOpt(interp,multiConfigTable,tableIndex,parPtr);
        Tcl_Free(parPtr);
        return 1;
    }
    return 0;
}

/*----------------------------------------------------------------------
 *
 * curlEventSetup --
 *
 *  This function is invoked by Tcl just after curlMultiAutoTransfer and
 *  then every time just before curlEventCheck, I only use to set the
 *  maximun time without checking for events
 *
 *  NOTE: I hate having a fixed value, I will have to look into it.
 *
 * Parameters:
 *  They are passed automagically by Tcl, but I don't use them.
 *----------------------------------------------------------------------
 */

void
curlEventSetup(ClientData clientData, int flags) {
    Tcl_Time     time = {0 , 0};

    Tcl_SetMaxBlockTime(&time);
}

/*----------------------------------------------------------------------
 *
 * curlEventCheck --
 *
 *	Invoked automagically by Tcl from time to time, we check if there
 *  are any active transfer, if so we put an event in the queue so that
 *  'curl_multi_perfom' will be eventually called, if not we delete
 *  the event source.
 *
 * Parameters:
 *  They are passed automagically by Tcl.
 *----------------------------------------------------------------------
 */

void
curlEventCheck(ClientData clientData, int flags) {
    struct curlMultiObjData*    curlMultiData = (struct curlMultiObjData *)clientData;
    struct curlEvent*           curlEventPtr;
    int                         selectCode;

    if (curlMultiData->busy || curlMultiData->deletePending) return;
    selectCode = curlMultiGetActiveTransfers(curlMultiData);

    if (curlMultiData->runningTransfers == 0) {
        Tcl_DeleteEventSource((Tcl_EventSetupProc *)curlEventSetup, 
                (Tcl_EventCheckProc *)curlEventCheck, (ClientData *)curlMultiData);
    } else {
        if (selectCode >= 0) {
            curlEventPtr = (struct curlEvent *)Tcl_Alloc(sizeof(struct curlEvent));
            curlEventPtr->proc = curlEventProc;
            curlEventPtr->curlMultiData = curlMultiData;
            Tcl_QueueEvent ((Tcl_Event *)curlEventPtr,TCL_QUEUE_TAIL);
        }
    }
}

/*----------------------------------------------------------------------
 *
 * curlEventProc --
 *
 *	Finally Tcl event loop decides it is time to transfer something.
 *
 * Parameters:
 *  They are passed automagically by Tcl.
 *----------------------------------------------------------------------
 */ 

int
curlEventProc(Tcl_Event* evPtr,int flags) {
    struct curlMultiObjData* curlMultiData;
    Tcl_Obj*                 tclCommandObjPtr;
    char                     tclCommand[300];

    curlMultiData = (struct curlMultiObjData *)((struct curlEvent *)evPtr)->curlMultiData;
    if (curlMultiData->busy) return 0;

    Tcl_Preserve(curlMultiData);
    curlMultiDrive(curlMultiData);
    if (!curlMultiData->deletePending && curlMultiData->runningTransfers == 0) {
        if (curlMultiData->postCommand != NULL) {
            snprintf(tclCommand,299,"%s",curlMultiData->postCommand);
            tclCommandObjPtr = Tcl_NewStringObj(tclCommand,-1);
            if (Tcl_EvalObjEx(curlMultiData->interp,tclCommandObjPtr,TCL_EVAL_GLOBAL) != TCL_OK) {
/*
                fprintf(stdout,"Error invoking command\n");
                fprintf(stdout,"Error: %s\n",Tcl_GetString(Tcl_GetObjResult(curlMultiData->interp)));
 */
            }
        }
    }
    Tcl_Release(curlMultiData);

    return 1;
}
