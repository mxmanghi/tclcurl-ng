/*
 * tclcurl.c --
 *
 * Implementation of the TclCurl extension that creates the curl namespace
 * so that Tcl interpreters can access libcurl.
 *
 * This file is partially derived from tclcurl-fa.
 *
 * Copyright (c) 2001-2011 Andres Garcia Garcia
 * Copyright (c) 2024-2026 Massimo Manghi
 *
 * SPDX-License-Identifier: TCL
 *
 * See the file "license.terms" at the top level of this distribution
 * for information on usage and redistribution of this file, and for the
 * complete disclaimer of warranties and limitation of liability.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <stddef.h>
#include <tcl.h>
#include "tclcurl.h"

#ifdef _WIN32
#define UNICODE
#define _UNICODE
#include <tchar.h>
#endif

#include "tclcurl.h"
#include "curl_mime.h"
#include "multi.h"

#ifndef _WIN32
#include <unistd.h>
#endif

#include <stddef.h>  /* for size_t */

#ifndef multi_h
#ifdef TCL_THREADS
    TCL_DECLARE_MUTEX(cookieLock)
    TCL_DECLARE_MUTEX(dnsLock)
    TCL_DECLARE_MUTEX(sslLock)
    TCL_DECLARE_MUTEX(connectLock)

    void curlShareLockFunc   (CURL* handle, curl_lock_data data, curl_lock_access access, void* userptr);
    void curlShareUnLockFunc (CURL* handle, curl_lock_data data, void* userptr);
#endif
#endif

const static char* lockData[] = {
    "cookies", "dns", (char *)NULL
};

const static char* shareCmd[] = {
    "share", "unshare", "cleanup", (char *)NULL
};

const static char* versionInfoTable[] = {
    "-version",    "-versionnum",    "-host",         "-features",
    "-sslversion", "-sslversionnum", "-libzversion",
    "-protocols",  (char *)NULL
};

#define TCLCURL_COMMANDS(X) \
    X(TCLCURL_CMD_SETOPT,"setopt")       \
    X(TCLCURL_CMD_PERFORM,"perform")     \
    X(TCLCURL_CMD_GETINFO,"getinfo")     \
    X(TCLCURL_CMD_CLEANUP,"cleanup")     \
    X(TCLCURL_CMD_CONFIGURE,"configure") \
    X(TCLCURL_CMD_DUPHANDLE,"duphandle") \
    X(TCLCURL_CMD_RESET,"reset")         \
    X(TCLCURL_CMD_PAUSE,"pause")         \
    X(TCLCURL_CMD_RESUME,"resume")

typedef enum {
#define X(sym,cmd) sym,
    TCLCURL_COMMANDS(X)
#undef X
    TCLCURL_CMD_COUNT
} tclcurl_cmd_id;

static const char* const commandTable[TCLCURL_CMD_COUNT] = {
#define X(sym, cmd) [sym] = cmd,
    TCLCURL_COMMANDS(X)
#undef X
};

static struct shcurlObjData*
curlGetShareDataFromToken(Tcl_Command tcl_cmd_shared_token)
{
    Tcl_CmdInfo info;

    if ((tcl_cmd_shared_token == NULL) || !Tcl_GetCommandInfoFromToken(tcl_cmd_shared_token,&info)) {
        return NULL;
    }

    return (struct shcurlObjData *) info.objClientData;
}

static void
curlLinkEasyToShare(struct curlObjData* curlData, struct shcurlObjData* shcurlData)
{
    curlData->tcl_cmd_shared_token = shcurlData->tcl_cmd_token;
    curlData->nextSharedHandle = shcurlData->users;
    shcurlData->users = curlData;
}

void
curlDetachShareHandle(struct curlObjData* curlData)
{
    struct shcurlObjData* shcurlData;
    struct curlObjData** linkPtr;

    if (curlData->tcl_cmd_shared_token == NULL) {
        curlData->nextSharedHandle = NULL;
        return;
    }

    if (curlData->curl != NULL) {
        curl_easy_setopt(curlData->curl, CURLOPT_SHARE, NULL);
    }

    shcurlData = curlGetShareDataFromToken(curlData->tcl_cmd_shared_token);
    if (shcurlData != NULL) {
        for (linkPtr = &shcurlData->users; *linkPtr != NULL; linkPtr = &(*linkPtr)->nextSharedHandle) {
            if (*linkPtr == curlData) {
                *linkPtr = curlData->nextSharedHandle;
                break;
            }
        }
    }

    curlData->tcl_cmd_shared_token = NULL;
    curlData->nextSharedHandle = NULL;
}


/*
 *----------------------------------------------------------------------
 *
 * Tclcurl_Init --
 *
 *  This procedure initializes the package
 *
 * Results:
 *  A standard Tcl result.
 *
 *----------------------------------------------------------------------
 */


#define TCLCURL_CREATE_CMD(curlcmd,tclcurlproc) \
        Tcl_CreateObjCommand (interp,curlcmd,tclcurlproc,(ClientData)NULL,(Tcl_CmdDeleteProc *)NULL);

EXTERN int
Tclcurl_Init (Tcl_Interp* interp) {

#ifdef USE_TCL_STUBS
    if (Tcl_InitStubs(interp,"8.6-10",0)==NULL) {
        return TCL_ERROR;
    }
#else
    if (Tcl_PkgRequire(interp,"Tcl","8.6-10",0)==NULL) {
        return TCL_ERROR;
    }
#endif

    TCLCURL_CREATE_CMD("::curl::init",curlInitObjCmd)
    TCLCURL_CREATE_CMD("::curl::version",curlVersion)
    TCLCURL_CREATE_CMD("::curl::escape",curlEscape)
    TCLCURL_CREATE_CMD("::curl::unescape",curlUnescape)
    TCLCURL_CREATE_CMD("::curl::versioninfo",curlVersionInfo)
    TCLCURL_CREATE_CMD("::curl::shareinit",curlShareInitObjCmd)
    TCLCURL_CREATE_CMD("::curl::easystrerror",curlEasyStringError)
    TCLCURL_CREATE_CMD("::curl::sharestrerror",curlShareStringError)
    TCLCURL_CREATE_CMD("::curl::multistrerror",curlMultiStringError)

    Tclcurl_MultiInit(interp);

    Tcl_PkgProvide(interp,"TclCurl",PACKAGE_VERSION);

    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlCreateObjCmd --
 *
 *  Looks for the first free handle (curl1, curl2,...) and creates a
 *  Tcl command for it.
 *
 * Results:
 *  A string with the name of the handle, don't forget to free it.
 *
 * Side effects:
 *  See the user documentation.
 *
 *----------------------------------------------------------------------
 */

Tcl_Obj*
curlCreateObjCmd (Tcl_Interp* interp,struct curlObjData*  curlData) {
    char                handleName[32];
    int                 i;
    Tcl_CmdInfo         info;
    Tcl_Command         tcl_cmd_token;

    /* We try with curl1, if it already exists with curl2...*/
    for (i = 0;;i++) {
        snprintf(handleName,sizeof(handleName),"curl%d",i);
        if (!Tcl_GetCommandInfo(interp,handleName,&info)) {
            tcl_cmd_token = Tcl_CreateObjCommand(interp,handleName,curlObjCmd,
                                                 (ClientData)curlData,
                                                 (Tcl_CmdDeleteProc *)curlDeleteCmd);
            break;
        }
    }
    curlData->tcl_cmd_token = tcl_cmd_token;

    return Tcl_NewStringObj(handleName,-1);
}

/*
 *----------------------------------------------------------------------
 *
 * curlInitObjCmd --
 *
 *  This procedure is invoked to process the "curl::init" Tcl command.
 *  See the user documentation for details on what it does.
 *
 * Results:
 *  A standard Tcl result.
 *
 * Side effects:
 *  See the user documentation.
 *
 *----------------------------------------------------------------------
 */

int
curlInitObjCmd (ClientData clientData,Tcl_Interp* interp,
                int objc,Tcl_Obj* const objv[]) {

    Tcl_Obj*            resultPtr;
    CURL*               curlHandle;
    struct curlObjData* curlData;
    Tcl_Obj*            handleObj;

    curlData = (struct curlObjData *)Tcl_Alloc(sizeof(struct curlObjData));
    if (curlData == NULL) {
        resultPtr = Tcl_NewStringObj("Couldn't allocate memory",-1);
        Tcl_SetObjResult(interp,resultPtr);
        return TCL_ERROR;
    }

    memset(curlData, 0, sizeof(struct curlObjData));
    curlData->interp = interp;

    /* This is required to be done when the package is loaded
     * and before any thread is created. It's not recommended to
     * assume curllib will call it implicitly */

    curl_global_init(CURL_GLOBAL_DEFAULT); 

    /* And then we call curl_easy_init() */

    curlHandle = curl_easy_init();
    if (curlHandle == NULL) {
        resultPtr = Tcl_NewStringObj("Couldn't open curl handle",-1);
        Tcl_SetObjResult(interp,resultPtr);
        return TCL_ERROR;
    }

    handleObj = curlCreateObjCmd(interp,curlData);

    /* This is the curl central data structure. In meany examples
     * it referred to as 'easy' because returned by the curl_easy_init() 
     * call */

    curlData->curl = curlHandle;

    Tcl_SetObjResult(interp,handleObj);

    return TCL_OK;
}

/* ----------------------------------------------------------------------
 *
 * curlObjCmd --
 *
 *  This procedure is invoked to process the "curl" commands.
 *  See the user documentation for details on what it does.
 *
 * Results:
 *  A standard Tcl result.
 *
 * Side effects:
 *  See the user documentation.
 *
 * ----------------------------------------------------------------------
 */

static int
curlDispatchObjCmd (ClientData clientData, Tcl_Interp* interp, int objc, Tcl_Obj* const objv[])
{
    struct curlObjData* curlData = (struct curlObjData *)clientData;
    CURL*               curlHandle = curlData->curl;
    int                 tableIndex;

    if (objc < 2) {
        Tcl_WrongNumArgs (interp,1,objv,"option arg ?arg?");
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj 
            (interp,objv[1],commandTable,"option",TCL_EXACT,&tableIndex) == TCL_ERROR) {
        return TCL_ERROR;
    }

    if (curlData->state != TCLCURL_IDLE			&&
             tableIndex != TCLCURL_CMD_GETINFO	&&
             tableIndex != TCLCURL_CMD_PAUSE	&&
			 tableIndex != TCLCURL_CMD_RESUME) {
        Tcl_SetObjResult(interp,Tcl_NewStringObj("handle is busy or attached to a multi handle",-1));
        return TCL_ERROR;
    }

    switch(tableIndex) {
        case TCLCURL_CMD_SETOPT:
            if (objc != 4) {
                Tcl_WrongNumArgs(interp,2,objv,"option value");
                return TCL_ERROR;
            }
            if (curlSetOptsTransfer(interp,curlData,objc,objv) == TCL_ERROR) {
                return TCL_ERROR;
            }
            break;
        case TCLCURL_CMD_PERFORM:
            if (objc != 2) {
                Tcl_WrongNumArgs(interp,2,objv,"");
                return TCL_ERROR;
            }
            if (curlPerform(interp,curlHandle,curlData)) {
                if (curlData->errorBuffer != NULL) {
                    Tcl_SetVar(interp, curlData->errorBuffer->varName,
                               curlData->errorBuffer->buffer, 0);
                }
                return TCL_ERROR;
            }
            break;
        case TCLCURL_CMD_GETINFO:
        {
            Tcl_Obj* resultObjPtr;

            if (objc != 3) {
                Tcl_WrongNumArgs(interp,2,objv,"option");
                return TCL_ERROR;
            }
            if (TclCurl_GetInfo(interp,objv[2],curlHandle,&resultObjPtr)) {
                return TCL_ERROR;
            }
            Tcl_SetObjResult(interp,resultObjPtr);
            break;
        }
        case TCLCURL_CMD_CLEANUP:
            if (objc != 2) {
                Tcl_WrongNumArgs(interp,2,objv,"");
                return TCL_ERROR;
            }
            Tcl_DeleteCommandFromToken(interp,curlData->tcl_cmd_token);
            break;
        case TCLCURL_CMD_CONFIGURE:
            if (objc < 4 || objc % 2) {
                Tcl_WrongNumArgs(interp,2,objv,"option value ?option value ...?");
                return TCL_ERROR;
            }
            if (curlConfigTransfer(interp,curlData,objc,objv) == TCL_ERROR) {
                return TCL_ERROR;
            }
            break;
        case TCLCURL_CMD_DUPHANDLE:
            if (objc != 2) {
                Tcl_WrongNumArgs(interp,2,objv,"");
                return TCL_ERROR;
            }
            if (curlDupHandle(interp,curlData,objc,objv) == TCL_ERROR) {
                return TCL_ERROR;
            }
            break;
        case TCLCURL_CMD_RESET:
            if (objc != 2) {
                Tcl_WrongNumArgs(interp,2,objv,"");
                return TCL_ERROR;
            }
            if (curlResetHandle(interp,curlData) == TCL_ERROR) {
                return TCL_ERROR;
            }
            break;
        case TCLCURL_CMD_PAUSE:
            if (objc != 2) {
                Tcl_WrongNumArgs(interp,2,objv,"");
                return TCL_ERROR;
            }
            if (curl_easy_pause(curlData->curl,CURLPAUSE_ALL) == TCL_ERROR) {
                return TCL_ERROR;
            }
            break;
        case TCLCURL_CMD_RESUME:
            if (objc != 2) {
                Tcl_WrongNumArgs(interp,2,objv,"");
                return TCL_ERROR;
            }
            if (curl_easy_pause(curlData->curl,CURLPAUSE_CONT) == TCL_ERROR) {
                return TCL_ERROR;
            }
            break;
    }
    return TCL_OK;
}

/* Keep command data alive if a Tcl callback deletes its command. */
int
curlObjCmd(ClientData clientData, Tcl_Interp* interp, int objc, Tcl_Obj* const objv[]) {
    struct curlObjData*   data = (struct curlObjData *)clientData;
    struct curlMultiObjData* owner = data->multiOwner;
    bool entered = (owner != NULL) && !owner->busy;
    int result;

    Tcl_Preserve(clientData);

    if (owner != NULL) Tcl_Preserve(owner);
    if (entered) owner->busy = 1;

    result = curlDispatchObjCmd(clientData,interp,objc,objv);
    if (entered) {
        owner->busy = 0;
        TclCurl_MultiReap(owner);
    }

    if (owner != NULL) Tcl_Release(owner);
    Tcl_Release(clientData);

    return result;
}

static void
#if TCL_MAJOR_VERSION >= 9
curlDestroyData (void* memory) {
#else
curlDestroyData (char* memory) {
#endif
    struct curlObjData* data = (struct curlObjData *)memory;
    data->state = TCLCURL_DESTROYING;
    curlDetachShareHandle(data);
    curl_easy_cleanup(data->curl);
    data->curl = NULL;
    curlCloseFiles(data);
    curlFreeSpace(data);
    Tcl_Free((char *)memory);
}

/*
 *----------------------------------------------------------------------
 *
 * curlDeleteCmd --
 *
 *  This procedure is invoked when curl handle is deleted.
 *
 * Results:
 *  A standard Tcl result.
 *
 * Side effects:
 *  Cleans the curl handle and frees the memory.
 *
 *----------------------------------------------------------------------
 */
int
curlDeleteCmd(ClientData clientData) {
    struct curlObjData*     curlData=(struct curlObjData *)clientData;
    Tcl_Preserve(curlData);
    curlData->tcl_cmd_token = NULL;
    curlData->deletePending = 1;
    Tcl_EventuallyFree(curlData,curlDestroyData);
    if (curlData->multiOwner != NULL && !curlData->multiOwner->busy) {
        TclCurl_MultiDetach(curlData);
    }
    Tcl_Release(curlData);

    return TCL_OK;
}

/*----------------------------------------------------------------------
 *
 * curlseek --
 *
 *  When the user requests the 'any' auth, libcurl may need
 *  to send the PUT/POST data more than once and thus may need to ask
 *  the app to "rewind" the read data stream to start.
 *
 *----------------------------------------------------------------------
 */

static int
curlseek(void* instream, curl_off_t offset, int origin)
{
    if (fseek ((FILE *)instream, 0, origin) == -1) {
          return CURLIOE_FAILRESTART;
    }
    return CURLIOE_OK;
}


/*
 *----------------------------------------------------------------------
 *
 * curlPerform --
 *
 *  Invokes the libcurl function 'curl_easy_perform'
 *
 * Parameter:
 *  interp: Pointer to the interpreter we are using.
 *  curlHandle: the curl handle for which the option is set.
 *  objc and objv: The usual in Tcl.
 *
 * Results:
 *  Standard Tcl return codes.
 *----------------------------------------------------------------------
 */
int
curlPerform(Tcl_Interp* interp,CURL* curlHandle,struct curlObjData* curlData) {
    int      exitCode;
    Tcl_Obj* resultPtr;

    if (curlData->errorBuffer) curlData->errorBuffer->buffer[0] = '\0';
    curlData->state = TCLCURL_PREPARING;
    if (curlOpenFiles(interp,curlData) || TclCurl_SetPostData(interp,curlData)) {
        curlCloseFiles(curlData);
        TclCurl_ResetPostData(curlData);
        curlData->state = TCLCURL_IDLE;
        return TCL_ERROR;
    }
    curlData->state = TCLCURL_EASY_RUNNING;
    exitCode = curl_easy_perform(curlHandle);
    TclCurl_MimeReportError(curlData);
    resultPtr = curlData->postData && curlData->postData->readError
        ? curlData->postData->readError : Tcl_NewIntObj(exitCode);
    Tcl_SetObjResult(interp,resultPtr);
    curlCloseFiles(curlData);
    TclCurl_ResetPostData(curlData);
    if (curlData->body) {
        curlSetBodyVarName(interp,curlData);
    }
    curlData->state = TCLCURL_IDLE;
    if (!curlData->deletePending && curlData->callbacks && curlData->callbacks->command) {
        Tcl_GlobalEval(interp,curlData->callbacks->command);
    }
    return exitCode;
}


/*
 *----------------------------------------------------------------------
 *
 * SetoptsList --
 *
 *  Prepares a slist for future use.
 *
 * Parameters:
 *  slistPtr: Pointer to the slist to prepare.
 *  objv: Tcl object with a list of the data.
 *
 * Results:
 *  0 if all went well.
 *  1 in case of error.
 *
 *----------------------------------------------------------------------
 */
int SetoptsList(Tcl_Interp* interp,struct curl_slist** slistPtr,Tcl_Obj* CONST objv) {
    Tcl_Size  i;
    Tcl_Size  headerNumber;
    Tcl_Obj** headers;

    if (slistPtr != NULL) {
        curl_slist_free_all(*slistPtr);
        *slistPtr = NULL;
    }

    if (Tcl_ListObjGetElements(interp,objv,&headerNumber,&headers) == TCL_ERROR) {
        return 1;
    }

    struct curl_slist* tmpPtr = NULL;
    for (i = 0;i < headerNumber;i++) {

        /* as stated in curl_slist_append manual page the returned pointer
           works also to return errors. An error (returned NULL) would overwrite
           slistPtr and its memory reference lost for good, therefore the returned
           value is saved in a temporary pointer and in case copied back */

        tmpPtr = curl_slist_append(*slistPtr,Tcl_GetString(headers[i]));
        if (tmpPtr == NULL) {
            curl_slist_free_all(*slistPtr);
            *slistPtr = NULL;
            return 1;
        }

        *slistPtr = tmpPtr;
    }
    return 0;
}

/*
 *----------------------------------------------------------------------
 *
 * curlErrorSetOpt --
 *
 *	When an error happens when setting an option, this function
 *	takes cares of reporting it
 *
 * Parameters:
 *	interp: Pointer to the interpreter we are using.
 *	option: The index of the option in 'optionTable'
 *	parPtr: String with the parameter we wanted to set the option to.
 *
 *----------------------------------------------------------------------
 */

void
curlErrorSetOpt(Tcl_Interp* interp,const char** configTable, int option, const char* parPtr) {
    Tcl_Obj* resultPtr;

    resultPtr = Tcl_ObjPrintf("setting option %s: %s",configTable[option],parPtr);
    Tcl_SetObjResult(interp,resultPtr);
}

/*
 *----------------------------------------------------------------------
 *
 * curlHeaderReader --
 *
 *  This is the function that will be invoked if the user wants to put
 *  the headers into a variable
 *
 * Parameters:
 *  header: string with the header line.
 *  size and nmemb: if so happens size * nmemb is the size of the
 *  header string.
 *  curlData: A pointer to the curlData structure for the transfer.
 *
 * Results:
 *  The number of bytes actually written or -1 in case of error, in
 *  which case 'libcurl' will abort the transfer.
 *
 *-----------------------------------------------------------------------
 */
size_t
curlHeaderReader(void* ptr,size_t size,size_t nmemb,FILE* curlDataPtr) {

    char*                header=ptr;
    struct curlObjData*  curlData=(struct curlObjData *)curlDataPtr;
    Tcl_RegExp           regExp;

    const char*          startPtr;
    const char*          endPtr;

    char*                headerName;
    char*                headerContent;
    char*                httpStatus;

    int                  match;
    int                  charLength;

    regExp=Tcl_RegExpCompile(curlData->interp,"(.*?)(?::\\s*)(.*?)(\\r*)(\\n)");
    match=Tcl_RegExpExec(curlData->interp,regExp,header,header);

    if (match) {
        Tcl_RegExpRange(regExp,1,&startPtr,&endPtr);
        charLength=endPtr-startPtr;
        headerName=Tcl_Alloc(charLength+1);
        strncpy(headerName,startPtr,charLength);
        headerName[charLength]=0;

        Tcl_RegExpRange(regExp,2,&startPtr,&endPtr);
        charLength=endPtr-startPtr;
        headerContent=Tcl_Alloc(charLength+1);
        strncpy(headerContent,startPtr,charLength);
        headerContent[charLength]=0;
        /* There may be multiple 'Set-Cookie' headers, so we use a list */
        if (Tcl_StringCaseMatch(headerName,"Set-Cookie",1)) {
            Tcl_SetVar2 (curlData->interp,
                         curlData->headerVar,headerName,
                         headerContent,TCL_LIST_ELEMENT|TCL_APPEND_VALUE);
        } else {
            Tcl_SetVar2(curlData->interp,
                        curlData->headerVar,headerName,
                        headerContent,0);
        }
        Tcl_Free(headerContent);
        Tcl_Free(headerName);
    }
    regExp=Tcl_RegExpCompile(curlData->interp,"(^(HTTP|http)[^\r]+)(\r*)(\n)");
    match=Tcl_RegExpExec(curlData->interp,regExp,header,header);
    if (match) {
        Tcl_RegExpRange(regExp,1,&startPtr,&endPtr);
        charLength=endPtr-startPtr;
        httpStatus=Tcl_Alloc(charLength+1);
        strncpy(httpStatus,startPtr,charLength);
        httpStatus[charLength]=0;

        Tcl_SetVar2(curlData->interp,curlData->headerVar,"http",httpStatus,0);
        Tcl_Free(httpStatus);
    }
    return size*nmemb;
}

/* Accumulated bytes belong to one transfer. Only the variable name is
 * carried over to a duplicate handle. */
void
tclcurl_body_set(struct curlObjData* data, char* name)
{
    TclCurlBody* body = data->body;

    if (body) {
        Tcl_Free(body->varName);
        Tcl_Free(body->memory);
        Tcl_Free((char *)body);
        data->body = NULL;
    }
    if (name) {
        body = (TclCurlBody *)Tcl_Alloc(sizeof(*body));
        body->varName = curlstrdup(name);
        body->memory = NULL;
        body->size = 0;
        data->body = body;
    }
}

static void
tclcurl_cancel_release(Tcl_Interp* interp, TclCurlCancel* cancel)
{
    if (cancel && --cancel->references == 0) {
        Tcl_UnlinkVar(interp, cancel->varName);
        Tcl_Free(cancel->varName);
        Tcl_Free((char *)cancel);
    }
}

int
tclcurl_cancel_set(struct curlObjData* data, char* name)
{
    TclCurlCancel* cancel = NULL;

    if (data->cancel && !strcmp(data->cancel->varName, name)) return TCL_OK;
    if (*name) {
        cancel = (TclCurlCancel *)Tcl_Alloc(sizeof(*cancel));
        cancel->varName = curlstrdup(name);
        cancel->requested = 0;
        cancel->references = 1;
        if (Tcl_LinkVar(data->interp, name, (char *)&cancel->requested, TCL_LINK_INT) != TCL_OK) {
            Tcl_Free(cancel->varName);
            Tcl_Free((char *)cancel);
            return TCL_ERROR;
        }
    }
    tclcurl_cancel_release(data->interp, data->cancel);
    data->cancel = cancel;
    return TCL_OK;
}

static int
tclcurl_cancel_requested(TclCurlCancel* cancel)
{
    if (!cancel || !cancel->requested) return 0;
    cancel->requested = 0;
    return 1;
}

/*
 *----------------------------------------------------------------------
 *
 * curlBodyReader --
 *
 *  This is the function that will be invoked as a callback while 
 *  transferring the body of a request into a Tcl variable.
 *
 *  This function has been adapted from an example in libcurl's FAQ.
 *
 * Parameters:
 *  header: string with the header line.
 *  size and nmemb: it so happens size * nmemb if the size of the
 *  header string.
 *  curlData: A pointer to the curlData structure for the transfer.
 *
 * Results:
 *  The number of bytes actually written or -1 in case of error, in
 *  which case 'libcurl' will abort the transfer.
 *
 *-----------------------------------------------------------------------
 */
size_t
curlBodyReader(void* ptr,size_t size,size_t nmemb,FILE* curlDataPtr) {

    TclCurlBody* body = ((struct curlObjData *)curlDataPtr)->body;
    size_t bytes;

    if (!size || !nmemb || nmemb > (TCL_SIZE_MAX - body->size) / size) return 0;
    bytes = size * nmemb;
    body->memory = Tcl_Realloc(body->memory, body->size + bytes);
    memcpy(body->memory + body->size, ptr, bytes);
    body->size += bytes;
    return bytes;
}

/*
 *----------------------------------------------------------------------
 *
 * curlProgressCallback --
 *
 *  This is the function that will be invoked as a callback during a  
 *  transfer.
 *
 *  This function has been adapted from an example in libcurl's FAQ.
 *
 * Parameters:
 *  clientData: The curlData struct for the transfer.
 *  dltotal: Total amount of bytes to download.
 *  dlnow: Bytes downloaded so far.
 *  ultotal: Total amount of bytes to upload.
 *  ulnow: Bytes uploaded so far.
 *
 * Results:
 *  Returning a non-zero value will make 'libcurl' abort the transfer
 *  and return 'CURLE_ABORTED_BY_CALLBACK'.
 *
 *-----------------------------------------------------------------------
 */
int
curlProgressCallback(void* clientData,curl_off_t dltotal,curl_off_t dlnow,
        curl_off_t ultotal,curl_off_t ulnow) {

    struct curlObjData*    curlData=(struct curlObjData *)clientData;
    Tcl_Obj*               tclProcPtr;

    if (tclcurl_cancel_requested(curlData->cancel)) return -1;

    tclProcPtr = Tcl_DuplicateObj(curlData->callbacks->progressProc);
    Tcl_ListObjAppendElement(curlData->interp, tclProcPtr, Tcl_NewWideIntObj((Tcl_WideInt)dltotal));
    Tcl_ListObjAppendElement(curlData->interp, tclProcPtr, Tcl_NewWideIntObj((Tcl_WideInt)dlnow));
    Tcl_ListObjAppendElement(curlData->interp, tclProcPtr, Tcl_NewWideIntObj((Tcl_WideInt)ultotal));
    Tcl_ListObjAppendElement(curlData->interp, tclProcPtr, Tcl_NewWideIntObj((Tcl_WideInt)ulnow));
    Tcl_IncrRefCount(tclProcPtr);

    if (Tcl_EvalObjEx(curlData->interp,tclProcPtr,TCL_EVAL_GLOBAL)!=TCL_OK) {
        Tcl_DecrRefCount(tclProcPtr);
        return -1;
    }
    Tcl_DecrRefCount(tclProcPtr);
    return 0;
}

/*
 *----------------------------------------------------------------------
 *
 * curlWriteProcInvoke --
 *
 *  This is the function that will be invoked as a callback when the user
 *  wants to invoke a Tcl procedure to write the recieved data.
 *
 *  This function has been adapted from an example in libcurl's FAQ.
 *
 * Parameters:
 *  ptr: A pointer to the data.
 *  size and nmemb: it so happens size * nmemb if the size of the
 *  data read.
 *  curlData: A pointer to the curlData structure for the transfer.
 *
 * Results:
 *  The number of bytes actually written or -1 in case of error, in
 *  which case 'libcurl' will abort the transfer.
 *
 *-----------------------------------------------------------------------
 */
size_t
curlWriteProcInvoke(void* ptr,size_t size,size_t nmemb,FILE* curlDataPtr) {
    register int realsize = size * nmemb;
    struct curlObjData* curlData = (struct curlObjData *)curlDataPtr;
    register int        curl_retcode;
    int                 code;
    int                 cmd_list_size;
    const char**        argvPtr;
    Tcl_Size            argcPtr;
    Tcl_Obj**           objList;
    int                 i;

    if (tclcurl_cancel_requested(curlData->cancel)) return -1;

    curl_retcode = realsize;
    if (Tcl_SplitList(curlData->interp,curlData->callbacks->writeProc,&argcPtr,&argvPtr) != TCL_OK) {
        return -1;
    }

    cmd_list_size = argcPtr;

    objList = (Tcl_Obj **) Tcl_Alloc((cmd_list_size+1)*sizeof(Tcl_Obj*));
    for (i = 0; i < cmd_list_size; i++) {
        objList[i] = Tcl_NewStringObj(argvPtr[i],-1);
        Tcl_IncrRefCount(objList[i]);
    }
    objList[cmd_list_size] = Tcl_NewByteArrayObj(ptr,realsize);
    Tcl_IncrRefCount(objList[cmd_list_size]);

    code = Tcl_EvalObjv(curlData->interp,cmd_list_size+1,objList,TCL_EVAL_GLOBAL);
    if (code != TCL_OK) {
        curl_retcode = -1;
    }
    for (i = 0; i <= cmd_list_size; i++) { Tcl_DecrRefCount(objList[i]); }
    Tcl_Free((char *)objList);
    Tcl_Free((char *)argvPtr);
    return curl_retcode;
}

/*
 *----------------------------------------------------------------------
 *
 * curlReadProcInvoke --
 *
 *  This is the function that will be invoked as a callback when the user
 *  wants to invoke a Tcl procedure to read the data to send.
 *
 * Parameters:
 *  header: string with the header line.
 *  size and nmemb: it so happens size * nmemb if the size of the
 *  header string.
 *  curlData: A pointer to the curlData structure for the transfer.
 *
 * Results:
 *  The number of bytes actually read or CURL_READFUNC_ABORT in case
 *  of error, in which case 'libcurl' will abort the transfer.
 *
 *-----------------------------------------------------------------------
 */
size_t
curlReadProcInvoke(void* ptr,size_t size,size_t nmemb,FILE* curlDataPtr) {
    register int realsize = size * nmemb;
    struct curlObjData*  curlData=(struct curlObjData *)curlDataPtr;
    Tcl_Obj*             tclProcPtr;
    Tcl_Obj*             readDataPtr;
    unsigned char*       readBytes;
    Tcl_Size             sizeRead;

    if (tclcurl_cancel_requested(curlData->cancel)) return CURL_READFUNC_ABORT;
    tclProcPtr=Tcl_ObjPrintf("%s %d",curlData->callbacks->readProc,realsize);
    Tcl_IncrRefCount(tclProcPtr);
    if (Tcl_EvalObjEx(curlData->interp,tclProcPtr,TCL_EVAL_GLOBAL)!=TCL_OK) {
        Tcl_DecrRefCount(tclProcPtr);
        return CURL_READFUNC_ABORT;
    }
    Tcl_DecrRefCount(tclProcPtr);
    readDataPtr=Tcl_GetObjResult(curlData->interp);
    readBytes=Tcl_GetByteArrayFromObj(readDataPtr,&sizeRead);
    memcpy(ptr,readBytes,sizeRead);

    return sizeRead;
}

/*
 *----------------------------------------------------------------------
 *
 * curlChunkBgnProcInvoke --
 *
 *  This is the function that will be invoked as a callback when the user
 *  wants to invoke a Tcl procedure to process every wildcard matching file
 *  on a ftp transfer.
 *
 * Parameters:
 *  transfer_info: a curl_fileinfo structure about the file.
 *  curlData: A pointer to the curlData structure for the transfer.
 *  remains: number of chunks remaining.
 *
 *-----------------------------------------------------------------------
 */
long
curlChunkBgnProcInvoke (const void* transfer_info, void* curlDataPtr, int remains) {
    struct curlObjData*             curlData=(struct curlObjData *)curlDataPtr;
    Tcl_Obj*                        tclProcPtr;
    int                             i;
    const struct curl_fileinfo*     fileinfoPtr=(const struct curl_fileinfo *)transfer_info;

    if (curlData->wildcard->chunkBgnVar==NULL) {
        curlData->wildcard->chunkBgnVar=curlstrdup("fileData");
    }

    Tcl_SetVar2(curlData->interp,curlData->wildcard->chunkBgnVar,"filename",
            fileinfoPtr->filename,0);

    switch(fileinfoPtr->filetype) {
        case 0:
            Tcl_SetVar2(curlData->interp,curlData->wildcard->chunkBgnVar,"filetype","file",0);
            break;
        case 1:
            Tcl_SetVar2(curlData->interp,curlData->wildcard->chunkBgnVar,"filetype","directory",0);
            break;
        case 2:
            Tcl_SetVar2(curlData->interp,curlData->wildcard->chunkBgnVar,"filetype","symlink",0);
            break;
        case 3:
            Tcl_SetVar2(curlData->interp,curlData->wildcard->chunkBgnVar,"filetype","device block",0);
            break;
        case 4:
            Tcl_SetVar2(curlData->interp,curlData->wildcard->chunkBgnVar,"filetype","device char",0);
            break;
        case 5:
            Tcl_SetVar2(curlData->interp,curlData->wildcard->chunkBgnVar,"filetype","named pipe",0);
            break;
        case 6:
            Tcl_SetVar2(curlData->interp,curlData->wildcard->chunkBgnVar,"filetype","socket",0);
            break;
        case 7:
            Tcl_SetVar2(curlData->interp,curlData->wildcard->chunkBgnVar,"filetype","door",0);
            break;
        case 8:
            Tcl_SetVar2(curlData->interp,curlData->wildcard->chunkBgnVar,"filetype","error",0);
            break;
    }

    Tcl_SetVar2Ex(curlData->interp,curlData->wildcard->chunkBgnVar,"time",
            Tcl_NewLongObj(fileinfoPtr->time),0);

    Tcl_SetVar2Ex(curlData->interp,curlData->wildcard->chunkBgnVar,"perm",
            Tcl_NewIntObj(fileinfoPtr->perm),0);

    Tcl_SetVar2Ex(curlData->interp,curlData->wildcard->chunkBgnVar,"uid",
            Tcl_NewIntObj(fileinfoPtr->uid),0);
    Tcl_SetVar2Ex(curlData->interp,curlData->wildcard->chunkBgnVar,"gid",
            Tcl_NewIntObj(fileinfoPtr->gid),0);
    Tcl_SetVar2Ex(curlData->interp,curlData->wildcard->chunkBgnVar,"size",
            Tcl_NewLongObj(fileinfoPtr->size),0);
    Tcl_SetVar2Ex(curlData->interp,curlData->wildcard->chunkBgnVar,"hardlinks",
            Tcl_NewIntObj(fileinfoPtr->hardlinks),0);
    Tcl_SetVar2Ex(curlData->interp,curlData->wildcard->chunkBgnVar,"flags",
            Tcl_NewIntObj(fileinfoPtr->flags),0);

    tclProcPtr=Tcl_ObjPrintf("%s %d",curlData->wildcard->chunkBgnProc,remains);
    Tcl_IncrRefCount(tclProcPtr);
    if (Tcl_EvalObjEx(curlData->interp,tclProcPtr,TCL_EVAL_GLOBAL)!=TCL_OK) {
        Tcl_DecrRefCount(tclProcPtr);
        return CURL_CHUNK_BGN_FUNC_FAIL;
    }
    Tcl_DecrRefCount(tclProcPtr);

    if (Tcl_GetIntFromObj(curlData->interp,Tcl_GetObjResult(curlData->interp),&i)!=TCL_OK) {
        return CURL_CHUNK_BGN_FUNC_FAIL;
    }
    switch(i) {
        case 0:
            return CURL_CHUNK_BGN_FUNC_OK;
        case 1:
            return CURL_CHUNK_BGN_FUNC_SKIP;
    }
    return CURL_CHUNK_BGN_FUNC_FAIL;
}

/*
 *----------------------------------------------------------------------
 *
 * curlChunkEndProcInvoke --
 *
 *  This is the function that will be invoked every time a file has
 *  been downloaded or skipped, it does little more than called the
 *  given proc.
 *
 * Parameters:
 *  curlData: A pointer to the curlData structure for the transfer.
 *
 * Results:
 *
 *-----------------------------------------------------------------------
 */
long
curlChunkEndProcInvoke (void* curlDataPtr) {

    struct curlObjData*      curlData=(struct curlObjData *)curlDataPtr;
    Tcl_Obj*                 tclProcPtr;
    int                      i;

    tclProcPtr=Tcl_NewStringObj(curlData->wildcard->chunkEndProc,-1);
    Tcl_IncrRefCount(tclProcPtr);
    if (Tcl_EvalObjEx(curlData->interp,tclProcPtr,TCL_EVAL_GLOBAL)!=TCL_OK) {
        Tcl_DecrRefCount(tclProcPtr);
        return CURL_CHUNK_END_FUNC_FAIL;
    }
    Tcl_DecrRefCount(tclProcPtr);

    if (Tcl_GetIntFromObj(curlData->interp,Tcl_GetObjResult(curlData->interp),&i)!=TCL_OK) {
        return CURL_CHUNK_END_FUNC_FAIL;
    }
    if (i==1) {
        return CURL_CHUNK_BGN_FUNC_FAIL;
    }
    return CURL_CHUNK_END_FUNC_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlfnmatchProcInvoke --
 *
 *  This is the function that will be invoked to tell whether a filename
 *  matches a pattern when doing a 'wildcard' download. It invokes a Tcl
 *  proc to do the actual work.
 *
 * Parameters:
 *  curlData: A pointer to the curlData structure for the transfer.
 *  pattern: The pattern to match.
 *  filename: The file name to be matched.
 *
 *-----------------------------------------------------------------------
 */
int
curlfnmatchProcInvoke(void* curlDataPtr, const char* pattern, const char* filename) {

    struct curlObjData*      curlData=(struct curlObjData *)curlDataPtr;
    Tcl_Obj*                 tclProcPtr;
    int                      i;

    tclProcPtr=Tcl_ObjPrintf("%s %s %s",curlData->wildcard->fnmatchProc,pattern,filename);
    Tcl_IncrRefCount(tclProcPtr);
    if (Tcl_EvalObjEx(curlData->interp,tclProcPtr,TCL_EVAL_GLOBAL)!=TCL_OK) {
        Tcl_DecrRefCount(tclProcPtr);
        return CURL_FNMATCHFUNC_FAIL;
    }
    Tcl_DecrRefCount(tclProcPtr);

    if (Tcl_GetIntFromObj(curlData->interp,Tcl_GetObjResult(curlData->interp),&i)!=TCL_OK) {
        return CURL_FNMATCHFUNC_FAIL;
    }
    switch(i) {
        case 0:
            return CURL_FNMATCHFUNC_MATCH;
        case 1:
            return CURL_FNMATCHFUNC_NOMATCH;
    }
    return CURL_FNMATCHFUNC_FAIL;
}

/*
 *----------------------------------------------------------------------
 *
 * curlshkeyextract --
 *
 *  Out of one of libcurl's ssh key struct, this function will return a 
 *  Tcl_Obj with a list, the first element is the type ok key, the second
 *  the key itself.
 *
 * Parameters:
 *  interp: The interp need to deal with the objects.
 *  key: a curl_khkey struct with the key.
 *
 * Results:
 *  The object with the list.
 *
 *-----------------------------------------------------------------------
 */
Tcl_Obj*
curlsshkeyextract(Tcl_Interp* interp,const struct curl_khkey* key) {

    Tcl_Obj*         keyObjPtr;

    keyObjPtr=Tcl_NewListObj(0,(Tcl_Obj **)NULL);

    switch(key->keytype) {
        case CURLKHTYPE_RSA1:
            Tcl_ListObjAppendElement(interp,keyObjPtr,Tcl_NewStringObj("rsa1",-1));
            break;
        case CURLKHTYPE_RSA:
            Tcl_ListObjAppendElement(interp,keyObjPtr,Tcl_NewStringObj("rsa",-1));
            break;
        case CURLKHTYPE_DSS:
            Tcl_ListObjAppendElement(interp,keyObjPtr,Tcl_NewStringObj("dss",-1));
            break;
        default:
            Tcl_ListObjAppendElement(interp,keyObjPtr,Tcl_NewStringObj("unknnown",-1));
            break;
    }
    Tcl_ListObjAppendElement(interp,keyObjPtr,Tcl_NewStringObj(key->key,-1));

    return keyObjPtr;
}

/*
 *----------------------------------------------------------------------
 *
 * curlshkeycallback --
 *
 *  This is the function that will be invoked as a callback when the user
 *  wants to invoke a Tcl procedure to decide about this new ssh host
 *
 * Parameters:
 *  curl: curl's easy handle for the connection.
 *  knownkey:    The key from the hosts_file.
 *  foundkey:    The key from the remote site.
 *  match:       What libcurl thinks about how they match
 *  curlDataPtr: Points to the structure with all the TclCurl data
 *               for the connection.
 *
 * Results:
 *  A libcurl return code so that libcurl knows what to do.
 *
 *-----------------------------------------------------------------------
 */
size_t
curlsshkeycallback(CURL* curl ,const struct curl_khkey* knownkey,
        const struct curl_khkey* foundkey, enum curl_khmatch match,void* curlDataPtr) {

    struct curlObjData*  tclcurlDataPtr=(struct curlObjData *)curlDataPtr;
    Tcl_Interp*          interp;

    Tcl_Obj*             objv[4];
    Tcl_Obj*             returnObjPtr;

    int                  action;
    int                  i;
    int                  result;

    interp=tclcurlDataPtr->interp;

    objv[0]=Tcl_NewStringObj(tclcurlDataPtr->callbacks->sshkeycallProc,-1);
    objv[1]=curlsshkeyextract(interp,knownkey);
    objv[2]=curlsshkeyextract(interp,foundkey);

    switch(match) {
        case CURLKHMATCH_OK:
            objv[3]=Tcl_NewStringObj("match",-1);
            break;
        case CURLKHMATCH_MISMATCH:
            objv[3]=Tcl_NewStringObj("mismatch",-1);
            break;
        case CURLKHMATCH_MISSING:
            objv[3]=Tcl_NewStringObj("missing",-1);
            break;
        case CURLKHMATCH_LAST:
            objv[3]=Tcl_NewStringObj("error",-1);
    }

    for (i=0;i<4;i++) Tcl_IncrRefCount(objv[i]);
    result=Tcl_EvalObjv(interp,4,objv,TCL_EVAL_GLOBAL);
    for (i=0;i<4;i++) Tcl_DecrRefCount(objv[i]);
    if (result!=TCL_OK)      {return CURLKHSTAT_REJECT;}

    returnObjPtr=Tcl_GetObjResult(interp);

    if (Tcl_GetIntFromObj(interp,returnObjPtr,&action)!=TCL_OK)   {return CURLKHSTAT_REJECT;}

    switch(action) {
        case 0:
            return CURLKHSTAT_FINE_ADD_TO_FILE;
        case 1:
            return CURLKHSTAT_FINE;
        case 2:
            return CURLKHSTAT_REJECT;
        case 3:
            return CURLKHSTAT_DEFER;
    }
    return CURLKHSTAT_REJECT;
}

/*
 *----------------------------------------------------------------------
 *
 * curlDebugProcInvoke --
 *
 *  This is the function that will be invoked as a callback when the user
 *  wants to invoke a Tcl procedure to write the debug data produce by
 *  the verbose option.
 *
 * Parameters:
 *   curlHandle: A pointer to the handle for the transfer.
 *   infoType: Integer with the type of data.
 *   dataPtr: the data passed to the procedure.
 *   curlDataPtr: ointer to the curlData structure for the transfer.
 *
 * Results:
 *   The number of bytes actually written or -1 in case of error, in
 *   which case 'libcurl' will abort the transfer.
 *
 *-----------------------------------------------------------------------
 */
int
curlDebugProcInvoke(CURL* curlHandle, curl_infotype infoType,
        char*  dataPtr, size_t size, void*  curlDataPtr) {
    struct curlObjData*  curlData=(struct curlObjData *)curlDataPtr;
    Tcl_Obj*             objv[3];
    int                  i;

    if (tclcurl_cancel_requested(curlData->cancel)) return -1;

    objv[0]=Tcl_NewStringObj(curlData->callbacks->debugProc,-1);
    objv[1]=Tcl_NewIntObj(infoType);
    objv[2]=Tcl_NewByteArrayObj((const unsigned char *)dataPtr,size);
    for (i=0;i<3;i++) Tcl_IncrRefCount(objv[i]);
    Tcl_EvalObjv(curlData->interp,3,objv,TCL_EVAL_GLOBAL);
    for (i=0;i<3;i++) Tcl_DecrRefCount(objv[i]);

    return 0;
}

static TclCurlCallbacks*
tclcurl_callbacks_copy(const TclCurlCallbacks* source)
{
    TclCurlCallbacks* copy;

    if (!source) return NULL;
    copy = (TclCurlCallbacks *)Tcl_Alloc(sizeof(*copy));
    copy->progressProc = source->progressProc;
    if (copy->progressProc) Tcl_IncrRefCount(copy->progressProc);
    copy->writeProc = curlstrdup(source->writeProc);
    copy->readProc = curlstrdup(source->readProc);
    copy->debugProc = curlstrdup(source->debugProc);
    copy->sshkeycallProc = curlstrdup(source->sshkeycallProc);
    copy->command = curlstrdup(source->command);
    copy->completionProc = source->completionProc;
    if (copy->completionProc) Tcl_IncrRefCount(copy->completionProc);
    return copy;
}

static void
tclcurl_callbacks_free(TclCurlCallbacks* data)
{
    if (!data) return;
    if (data->progressProc) Tcl_DecrRefCount(data->progressProc);
    Tcl_Free(data->writeProc);
    Tcl_Free(data->readProc);
    Tcl_Free(data->debugProc);
    Tcl_Free(data->sshkeycallProc);
    Tcl_Free(data->command);
    if (data->completionProc) Tcl_DecrRefCount(data->completionProc);
    Tcl_Free((char *)data);
}

static TclCurlWildcard*
tclcurl_wildcard_copy(const TclCurlWildcard* source)
{
    TclCurlWildcard* copy;

    if (!source) return NULL;
    copy = (TclCurlWildcard *)Tcl_Alloc(sizeof(*copy));
    copy->chunkBgnProc = curlstrdup(source->chunkBgnProc);
    copy->chunkBgnVar = curlstrdup(source->chunkBgnVar);
    copy->chunkEndProc = curlstrdup(source->chunkEndProc);
    copy->fnmatchProc = curlstrdup(source->fnmatchProc);
    return copy;
}

static void
tclcurl_wildcard_free(TclCurlWildcard* data)
{
    if (!data) return;
    Tcl_Free(data->chunkBgnProc);
    Tcl_Free(data->chunkBgnVar);
    Tcl_Free(data->chunkEndProc);
    Tcl_Free(data->fnmatchProc);
    Tcl_Free((char *)data);
}

/*
 *----------------------------------------------------------------------
 *
 * curlFreeSpace --
 *
 *    Frees the space taken by a curlObjData struct either because we are
 *    deleting the handle or reseting it.
 *
 *  Parameter:
 *    interp: Pointer to the interpreter we are using.
 *    curlHandle: the curl handle for which the option is set.
 *    objc and objv: The usual in Tcl.
 *
 * Results:
 *	A standard Tcl result.
 *
 *----------------------------------------------------------------------
 */
void
curlFreeSpace(struct curlObjData* curlData) {

    tclcurl_lists_free(curlData->lists);
    tclcurl_file_free(&curlData->outFile);
    tclcurl_file_free(&curlData->inFile);
    tclcurl_file_free(&curlData->headerFile);
    tclcurl_file_free(&curlData->stderrFile);
    TclCurl_FreePostData(curlData);
    tclcurl_errorbuffer_free(curlData->errorBuffer);
    Tcl_Free(curlData->headerVar);
    tclcurl_body_set(curlData, NULL);
    tclcurl_cancel_release(curlData->interp, curlData->cancel);
    tclcurl_callbacks_free(curlData->callbacks);
    tclcurl_wildcard_free(curlData->wildcard);
}

/*
 *----------------------------------------------------------------------
 *
 * curlDupHandle --
 *
 *  This function is invoked by the 'duphandle' command, it will 
 *  create a duplicate of the given handle.
 *
 * Parameters:
 *  The stantard parameters for Tcl commands
 *
 * Results:
 *  A standard Tcl result.
 *
 * Side effects:
 *  See the user documentation.
 *
 *----------------------------------------------------------------------
 */
int
curlDupHandle(Tcl_Interp* interp, struct curlObjData* curlData,
        int objc, Tcl_Obj* const objv[]) {

    CURL*                newCurlHandle;
    Tcl_Obj*             result;
    struct curlObjData*  newCurlData;
    Tcl_Obj*             handleObj;

    newCurlHandle=curl_easy_duphandle(curlData->curl);
    if (newCurlHandle == NULL) {
        result=Tcl_NewStringObj("Couldn't create new handle.",-1);
        Tcl_SetObjResult(interp,result);
        return TCL_ERROR;
    }

    newCurlData = (struct curlObjData *)Tcl_Alloc(sizeof(*newCurlData));
    memset(newCurlData, 0, sizeof(*newCurlData));
    newCurlData->curl = newCurlHandle;
    newCurlData->interp = interp;
    if (curlCopyCurlData(curlData, newCurlData) != TCL_OK) {
        curl_easy_cleanup(newCurlHandle);
        curlFreeSpace(newCurlData);
        Tcl_Free((char *)newCurlData);
        return TCL_ERROR;
    }
    if (newCurlData->tcl_cmd_shared_token != NULL) {
        struct shcurlObjData* 
				shcurlData = curlGetShareDataFromToken(newCurlData->tcl_cmd_shared_token);

        if (shcurlData == NULL) {
            curl_easy_cleanup(newCurlHandle);
            curlFreeSpace(newCurlData);
            Tcl_Free((char *) newCurlData);
            result = Tcl_NewStringObj("Couldn't duplicate handle with deleted share handle.",-1);
            Tcl_SetObjResult(interp,result);
            return TCL_ERROR;
        }
        curlLinkEasyToShare(newCurlData, shcurlData);
    }
    handleObj = curlCreateObjCmd(interp,newCurlData);

    Tcl_SetObjResult(interp,handleObj);
    return TCL_OK;
}


/*
 *----------------------------------------------------------------------
 *
 * curlResetHandle --
 *
 *  This function is invoked by the 'reset' command, it reset all the
 *  options in the handle to the state it had when 'init' was invoked.
 *
 * Parameters:
 *  The stantard parameters for Tcl commands
 *
 * Results:
 *  A standard Tcl result.
 *
 * Side effects:
 *	See the user documentation.
 *
 *----------------------------------------------------------------------
 */
int
curlResetHandle(Tcl_Interp* interp, struct curlObjData* curlData)  {
    CURL* curl = curlData->curl;
    Tcl_Command tcl_cmd_token = curlData->tcl_cmd_token;

    curlDetachShareHandle(curlData);
    curlCloseFiles(curlData);
    curl_easy_reset(curl);
    curlFreeSpace(curlData);
    memset(curlData, 0, sizeof(*curlData));
    curlData->curl = curl;
    curlData->tcl_cmd_token = tcl_cmd_token;
    curlData->interp = interp;

    return TCL_OK;

}

/*
 *----------------------------------------------------------------------
 *
 * curlVersion --
 *
 *	This procedure is invoked to process the "curl::init" Tcl command.
 *	See the user documentation for details on what it does.
 *
 * Parameters:
 *  The stantard parameters for Tcl commands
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
curlVersion (ClientData clientData, Tcl_Interp* interp,
    int objc,Tcl_Obj* const objv[]) {

    Tcl_Obj*     versionPtr;

    versionPtr=Tcl_ObjPrintf("TclCurl Version %s (%s)",TclCurlVersion,
                                                 curl_version());
    Tcl_SetObjResult(interp,versionPtr);

    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlEscape --
 *
 *  This function is invoked to process the "curl::escape" Tcl command.
 *  See the user documentation for details on what it does.
 *
 *
 * Parameters:
 *  The stantard parameters for Tcl commands
 *
 * Results:
 *  A standard Tcl result.
 *
 * Side effects:
 *  See the user documentation.
 *
 *----------------------------------------------------------------------
 */
int
curlEscape(ClientData clientData, Tcl_Interp* interp,
    int objc,Tcl_Obj* const objv[]) {

    Tcl_Obj*        resultObj;
    char*           escapedStr;

    escapedStr=curl_easy_escape(NULL,Tcl_GetString(objv[1]),0);

    if (!escapedStr) {
        resultObj=Tcl_NewStringObj("curl::escape bad parameter",-1);
        Tcl_SetObjResult(interp,resultObj);
        return TCL_ERROR;
    }
    resultObj=Tcl_NewStringObj(escapedStr,-1);
    Tcl_SetObjResult(interp,resultObj);
    curl_free(escapedStr);

    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlUnescape --
 *
 *  This function is invoked to process the "curl::Unescape" Tcl command.
 *  See the user documentation for details on what it does.
 *
 *
 * Parameters:
 *  The stantard parameters for Tcl commands
 *
 * Results:
 *  A standard Tcl result.
 *
 * Side effects:
 *  See the user documentation.
 *
 *----------------------------------------------------------------------
 */
int
curlUnescape(ClientData clientData, Tcl_Interp* interp,
    int objc,Tcl_Obj* const objv[]) {

    Tcl_Obj*        resultObj;
    char*           unescapedStr;

    unescapedStr=curl_easy_unescape(NULL,Tcl_GetString(objv[1]),0,NULL);
    if (!unescapedStr) {
        resultObj=Tcl_NewStringObj("curl::unescape bad parameter",-1);
        Tcl_SetObjResult(interp,resultObj);
        return TCL_ERROR;
    }
    resultObj=Tcl_NewStringObj(unescapedStr,-1);
    Tcl_SetObjResult(interp,resultObj);
    curl_free(unescapedStr);

    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlVersionInfo --
 *
 *  This function invokes 'curl_version_info' to query how 'libcurl' was
 *  compiled.
 *
 * Parameters:
 *  The standard parameters for Tcl commands, but nothing is used.
 *
 * Results:
 *  A standard Tcl result.
 *
 * Side effects:
 *  See the user documentation.
 *
 *----------------------------------------------------------------------
 */
int
curlVersionInfo (ClientData clientData, Tcl_Interp* interp,
    int objc,Tcl_Obj* const objv[]) {

    int                            tableIndex;
    int                            i;
    curl_version_info_data*        infoPtr;
    Tcl_Obj*                       resultObjPtr=NULL;

    if (objc!=2) {
        resultObjPtr=Tcl_NewStringObj("usage: curl::versioninfo -option",-1);
        Tcl_SetObjResult(interp,resultObjPtr);
        return TCL_ERROR;
    }

    if (Tcl_GetIndexFromObj(interp, objv[1], versionInfoTable, "option",
            TCL_EXACT,&tableIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }

    infoPtr=curl_version_info(CURLVERSION_NOW);

    switch(tableIndex) {
        case 0:
            resultObjPtr=Tcl_NewStringObj(infoPtr->version,-1);
            break;
        case 1:
            resultObjPtr=Tcl_ObjPrintf("%X",infoPtr->version_num);
            break;
        case 2:
            resultObjPtr=Tcl_NewStringObj(infoPtr->host,-1);
            break;
        case 3:
            resultObjPtr=Tcl_NewListObj(0,(Tcl_Obj **)NULL);
            if (infoPtr->features&CURL_VERSION_IPV6) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                        Tcl_NewStringObj("IPV6",-1));
            }
            if (infoPtr->features&CURL_VERSION_KERBEROS4) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                        Tcl_NewStringObj("KERBEROS4",-1));
            }
            if (infoPtr->features&CURL_VERSION_SSL) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                        Tcl_NewStringObj("SSL",-1));
            }
            if (infoPtr->features&CURL_VERSION_LIBZ) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                        Tcl_NewStringObj("LIBZ",-1));
            }
            if (infoPtr->features&CURL_VERSION_NTLM) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                        Tcl_NewStringObj("NTLM",-1));
            }
            if (infoPtr->features&CURL_VERSION_GSSNEGOTIATE) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                        Tcl_NewStringObj("GSSNEGOTIATE",-1));
            }
            if (infoPtr->features&CURL_VERSION_DEBUG) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                        Tcl_NewStringObj("DEBUG",-1));
            }
            if (infoPtr->features&CURL_VERSION_ASYNCHDNS) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                        Tcl_NewStringObj("ASYNCHDNS",-1));
            }
            if (infoPtr->features&CURL_VERSION_SPNEGO) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                        Tcl_NewStringObj("SPNEGO",-1));
            }
            if (infoPtr->features&CURL_VERSION_LARGEFILE) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                        Tcl_NewStringObj("LARGEFILE",-1));
            }
            if (infoPtr->features&CURL_VERSION_IDN) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                        Tcl_NewStringObj("IDN",-1));
            }
            if (infoPtr->features&CURL_VERSION_SSPI) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                        Tcl_NewStringObj("SSPI",-1));
            }
            break;
            if (infoPtr->features&CURL_VERSION_CONV) {
                Tcl_ListObjAppendElement(interp,resultObjPtr,
                                         Tcl_NewStringObj("CONV",-1));
            }
        case 4:
            resultObjPtr=Tcl_NewStringObj(infoPtr->ssl_version,-1);
            break;
        case 5:
            resultObjPtr=Tcl_NewLongObj(infoPtr->ssl_version_num);
            break;
        case 6:
            resultObjPtr=Tcl_NewStringObj(infoPtr->libz_version,-1);
            break;
        case 7:
        {
            resultObjPtr=Tcl_NewListObj(0,(Tcl_Obj **)NULL);
            for (i=0;;i++) {
                if (infoPtr->protocols[i]!=NULL) {
                    Tcl_ListObjAppendElement(interp,resultObjPtr,
                                             Tcl_NewStringObj(infoPtr->protocols[i],-1));
                } else {
                    break;
                }
            }
        }
    }

    Tcl_SetObjResult(interp,resultObjPtr);

    return TCL_OK;
}

/* Only named files are owned here. Configuration survives transfers,
 * while the stream is open only during a transfer. */

struct TclCurlFile {
    char*       name;
    FILE*       stream;
    unsigned    flags;
};

static TclCurlFile*
tclcurl_file_new(char* name, unsigned flags)
{
    TclCurlFile* file = (TclCurlFile *)Tcl_Alloc(sizeof(*file));

    file->name = curlstrdup(name);
    file->stream = NULL;
    file->flags = flags;
    return file;
}

static TclCurlFile*
tclcurl_file_copy(const TclCurlFile* file)
{
    return file ? tclcurl_file_new(file->name, file->flags) : NULL;
}

static void
tclcurl_file_close(TclCurlFile* file)
{
    if (file && file->stream) {
        fclose(file->stream);
        file->stream = NULL;
    }
}

void
tclcurl_file_free(TclCurlFile** slot)
{
    TclCurlFile* file = *slot;

    if (file) {
        tclcurl_file_close(file);
        Tcl_Free(file->name);
        Tcl_Free((char *)file);
        *slot = NULL;
    }
}

/* Options can only be changed on idle handles. */
void
tclcurl_file_set(TclCurlFile** slot, char* name, unsigned flags)
{
    tclcurl_file_free(slot);
    if (name) {
        *slot = tclcurl_file_new(name, flags);
    }
}

/* curl_easy_duphandle copies callback data pointers verbatim. Rebind
 * only active Tcl callbacks, leaving FILE destinations alone. */
static int
tclcurl_callbacks_rebind(struct curlObjData* data)
{
    TclCurlCallbacks* cb = data->callbacks;
    TclCurlWildcard* wild = data->wildcard;
    CURL* curl = data->curl;
    CURLcode code;

    if ((data->body || (cb && cb->writeProc)) &&
            (code = curl_easy_setopt(curl, CURLOPT_WRITEDATA, data))) goto error;
    if (data->headerVar &&
            (code = curl_easy_setopt(curl, CURLOPT_HEADERDATA, data))) goto error;
    if (cb) {
        if (cb->readProc && *cb->readProc &&
                (code = curl_easy_setopt(curl, CURLOPT_READDATA, data))) goto error;
        if (cb->progressProc &&
                (code = curl_easy_setopt(curl, CURLOPT_XFERINFODATA, data))) goto error;
        if (cb->debugProc &&
                (code = curl_easy_setopt(curl, CURLOPT_DEBUGDATA, data))) goto error;
        if (cb->sshkeycallProc &&
                (code = curl_easy_setopt(curl, CURLOPT_SSH_KEYDATA, data))) goto error;
    }
    if (wild) {
        if ((wild->chunkBgnProc || wild->chunkEndProc) &&
                (code = curl_easy_setopt(curl, CURLOPT_CHUNK_DATA, data))) goto error;
        if (wild->fnmatchProc &&
                (code = curl_easy_setopt(curl, CURLOPT_FNMATCH_DATA, data))) goto error;
    }
    return TCL_OK;

error:
    Tcl_SetObjResult(data->interp, Tcl_NewStringObj(curl_easy_strerror(code), -1));
    return TCL_ERROR;
}

/* Start with a zeroed, unpublished handle. Every acquired resource can
 * be released by curlFreeSpace even if a later copy fails. */
int
curlCopyCurlData(struct curlObjData* source, struct curlObjData* copy)
{
    copy->tcl_cmd_shared_token = source->tcl_cmd_shared_token;
    copy->transferText = source->transferText;
    copy->anyAuthFlag = source->anyAuthFlag;
    copy->outFile = tclcurl_file_copy(source->outFile);
    copy->inFile = tclcurl_file_copy(source->inFile);
    copy->headerFile = tclcurl_file_copy(source->headerFile);
    copy->stderrFile = tclcurl_file_copy(source->stderrFile);
    copy->headerVar = curlstrdup(source->headerVar);
    if (source->body) tclcurl_body_set(copy, source->body->varName);
    copy->callbacks = tclcurl_callbacks_copy(source->callbacks);
    copy->wildcard = tclcurl_wildcard_copy(source->wildcard);
    copy->cancel = source->cancel;
    if (copy->cancel) copy->cancel->references++;

    if (source->errorBuffer &&
            tclcurl_errorbuffer_set(copy, source->errorBuffer->varName) != TCL_OK) {
        return TCL_ERROR;
    }
    if (tclcurl_lists_copy(copy, source->lists) != TCL_OK) {
        Tcl_SetObjResult(copy->interp, Tcl_NewStringObj("Could not duplicate option lists", -1));
        return TCL_ERROR;
    }
    if (tclcurl_callbacks_rebind(copy) != TCL_OK) return TCL_ERROR;
    return TclCurl_CopyPostData(copy->interp, source, copy);
}

static int
tclcurl_file_open(Tcl_Interp* interp, struct curlObjData* data,
        TclCurlFile* file, CURLoption option)
{
    int writing;
    int text;
    CURLcode code;
#ifdef _WIN32
    Tcl_DString nativeString;
    TCHAR* nativeFile;
#endif

    if (!file) {
        return TCL_OK;
    }
    writing = file->flags & TCLCURL_FILE_WRITE;
    text = (file->flags & TCLCURL_FILE_TEXT) || data->transferText == 1;
#ifdef _WIN32
    nativeFile = Tcl_WinUtfToTChar(file->name, -1, &nativeString);
    file->stream = _tfopen(nativeFile, writing ? (text ? _T("w") : _T("wb"))
                                             : (text ? _T("r") : _T("rb")));
    Tcl_DStringFree(&nativeString);
#else
    file->stream = fopen(file->name, writing ? (text ? "w" : "wb")
                                            : (text ? "r" : "rb"));
#endif
    if (!file->stream) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("Couldn't open file %s", file->name));
        return TCL_ERROR;
    }

    code = curl_easy_setopt(data->curl, option, file->stream);
    if (code == CURLE_OK && option == CURLOPT_READDATA && data->anyAuthFlag) {
        code = curl_easy_setopt(data->curl, CURLOPT_SEEKFUNCTION, curlseek);
        if (code == CURLE_OK) {
            code = curl_easy_setopt(data->curl, CURLOPT_SEEKDATA, file->stream);
        }
    }
    if (code != CURLE_OK) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj(curl_easy_strerror(code), -1));
        return TCL_ERROR;
    }
    return TCL_OK;
}

/* Both easy and multi callers close partially opened sets on failure. */
int
curlOpenFiles(Tcl_Interp* interp, struct curlObjData* data)
{
    return tclcurl_file_open(interp, data, data->outFile, CURLOPT_WRITEDATA)
        || tclcurl_file_open(interp, data, data->inFile, CURLOPT_READDATA)
        || tclcurl_file_open(interp, data, data->headerFile, CURLOPT_HEADERDATA)
        || tclcurl_file_open(interp, data, data->stderrFile, CURLOPT_STDERR);
}

static void
tclcurl_file_detach(CURL* curl, TclCurlFile* file, CURLoption option, FILE* fallback)
{
    if (!file || !file->stream) {
        return;
    }
    if (curl) {
        curl_easy_setopt(curl, option, fallback);
        if (option == CURLOPT_READDATA) {
            curl_easy_setopt(curl, CURLOPT_SEEKDATA, NULL);
            curl_easy_setopt(curl, CURLOPT_SEEKFUNCTION, NULL);
        }
    }
    tclcurl_file_close(file);
}

void
curlCloseFiles(struct curlObjData* data)
{
    tclcurl_file_detach(data->curl, data->outFile, CURLOPT_WRITEDATA, stdout);
    tclcurl_file_detach(data->curl, data->inFile, CURLOPT_READDATA, stdin);
    tclcurl_file_detach(data->curl, data->headerFile, CURLOPT_HEADERDATA, stdout);
    tclcurl_file_detach(data->curl, data->stderrFile, CURLOPT_STDERR, stderr);
}

/*----------------------------------------------------------------------
 *
 * curlSetBodyVarName --
 *
 *  After performing a transfer, this function is invoked to set the 
 *  body of the recieved transfer into a user defined Tcl variable.
 *
 * Parameter:
 *  interp: The Tcl interpreter we are using.
 *  curlData: A pointer to the struct with the transfer data.
 *----------------------------------------------------------------------
 */
void
curlSetBodyVarName(Tcl_Interp* interp,struct curlObjData* curlDataPtr) {
    TclCurlBody* body = curlDataPtr->body;
    Tcl_Obj* name = Tcl_NewStringObj(body->varName, -1);
    Tcl_Obj* value = Tcl_NewByteArrayObj((unsigned char *)body->memory, body->size);

    /* A variable trace may reconfigure a just-detached multi handle. */
    Tcl_Free(body->memory);
    body->memory = NULL;
    body->size = 0;
    Tcl_IncrRefCount(name);
    Tcl_IncrRefCount(value);
    Tcl_ObjSetVar2(interp, name, NULL, value, 0);
    Tcl_DecrRefCount(value);
    Tcl_DecrRefCount(name);
}

/*----------------------------------------------------------------------
 *
 * curlstrdup --
 *	The same as strdup, but won't seg fault if the string to copy is NULL.
 *
 * Parameters:
 *	old: The original one.
 *
 * Results:
 *	Returns a pointer to the new string.
 *
 *----------------------------------------------------------------------
 */
char*
curlstrdup (char* old) {
    char*    tmpPtr;

    if (old == NULL) {
        return NULL;
    }
    tmpPtr = Tcl_Alloc(strlen(old)+1);
    strcpy(tmpPtr,old);

    return tmpPtr;
}

/*
 *----------------------------------------------------------------------
 *
 * curlCreateShareObjCmd --
 *
 *  Looks for the first free share handle (scurl1, scurl2,...) and
 *  creates a Tcl command for it.
 *
 * Results:
 *  A string with the name of the handle, don't forget to free it.
 *
 * Side effects:
 *  See the user documentation.
 *
 *----------------------------------------------------------------------
 */
Tcl_Obj*
curlCreateShareObjCmd (Tcl_Interp* interp,struct shcurlObjData*  shcurlData) {
    char                shandleName[32];
    int                 i;
    Tcl_CmdInfo         info;
    Tcl_Command         tcl_cmd_token;

    /* We try with scurl1, if it already exists with scurl2...*/
    for (i=1;;i++) {
        snprintf(shandleName,sizeof(shandleName),"scurl%d",i);
        if (!Tcl_GetCommandInfo(interp,shandleName,&info)) {
            tcl_cmd_token = Tcl_CreateObjCommand(interp,shandleName,curlShareObjCmd,
                                (ClientData)shcurlData,
                                (Tcl_CmdDeleteProc *)curlCleanUpShareCmd);
            break;
        }
    }
    shcurlData->tcl_cmd_token = tcl_cmd_token;

    return Tcl_NewStringObj(shandleName,-1);
}

/*
 *----------------------------------------------------------------------
 *
 * curlShareInitObjCmd --
 *
 *  This procedure is invoked to process the "curl::shareinit" Tcl command.
 *  See the user documentation for details on what it does.
 *
 * Results:
 *  A standard Tcl result.
 *
 * Side effects:
 *  See the user documentation.
 *
 *----------------------------------------------------------------------
 */

int
curlShareInitObjCmd (ClientData clientData, Tcl_Interp* interp,
        int objc,Tcl_Obj* const objv[]) {

    Tcl_Obj*               resultPtr;
    CURLSH*                shcurlHandle;
    struct shcurlObjData*  shcurlData;
    Tcl_Obj*               shandleObj;

    shcurlData=(struct shcurlObjData *)Tcl_Alloc(sizeof(struct shcurlObjData));
    if (shcurlData == NULL) {
        resultPtr=Tcl_NewStringObj("Couldn't allocate memory",-1);
        Tcl_SetObjResult(interp,resultPtr);
        return TCL_ERROR;
    }

    memset(shcurlData, 0, sizeof(struct shcurlObjData));

    shcurlHandle=curl_share_init();
    if (shcurlHandle == NULL) {
        resultPtr=Tcl_NewStringObj("Couldn't create share handle",-1);
        Tcl_SetObjResult(interp,resultPtr);
        return TCL_ERROR;
    }

    shandleObj=curlCreateShareObjCmd(interp,shcurlData);

    shcurlData->shandle=shcurlHandle;

    Tcl_SetObjResult(interp,shandleObj);

#ifdef TCL_THREADS
    curl_share_setopt(shcurlHandle, CURLSHOPT_LOCKFUNC, curlShareLockFunc);
    curl_share_setopt(shcurlHandle, CURLSHOPT_UNLOCKFUNC, curlShareUnLockFunc);
#endif

    return TCL_OK;
}

#ifdef TCL_THREADS
/*
 *----------------------------------------------------------------------
 *
 * curlShareLockFunc --
 *
 *  This will be the function invoked by libcurl when it wants to lock
 *  some data for the share interface.
 *
 * Side effects:
 *  See the user documentation.
 *
 *----------------------------------------------------------------------
 */

void
curlShareLockFunc (CURL* handle, curl_lock_data data, curl_lock_access access,
                   void* userptr) {

    switch(data) {
        case CURL_LOCK_DATA_COOKIE:
            Tcl_MutexLock(&cookieLock);
            break;
        case CURL_LOCK_DATA_DNS:
            Tcl_MutexLock(&dnsLock);
            break;
        case CURL_LOCK_DATA_SSL_SESSION:
            Tcl_MutexLock(&sslLock);
            break;
        case CURL_LOCK_DATA_CONNECT:
            Tcl_MutexLock(&connectLock);
            break;
        default:
            /* Prevent useless compile warnings */
            break;
    }
}

/*
 *----------------------------------------------------------------------
 *
 * curlShareUnLockFunc --
 *
 *  This will be the function invoked by libcurl when it wants to unlock
 *  the previously locked data.
 *
 * Side effects:
 *  See the user documentation.
 *
 *----------------------------------------------------------------------
 */
void
curlShareUnLockFunc(CURL* handle, curl_lock_data data, void* userptr) {

    switch(data) {
        case CURL_LOCK_DATA_COOKIE:
            Tcl_MutexUnlock(&cookieLock);
            break;
        case CURL_LOCK_DATA_DNS:
            Tcl_MutexUnlock(&dnsLock);
            break;
        case CURL_LOCK_DATA_SSL_SESSION:
            Tcl_MutexUnlock(&sslLock);
            break;
        case CURL_LOCK_DATA_CONNECT:
            Tcl_MutexUnlock(&connectLock);
            break;
        default:
            break;
    }
}

#endif

/*
 *----------------------------------------------------------------------
 *
 * curlShareObjCmd --
 *
 *   This procedure is invoked to process the "share curl" commands.
 *   See the user documentation for details on what it does.
 *
 * Results:
 *   A standard Tcl result.
 *
 * Side effects:
 *   See the user documentation.
 *
 *----------------------------------------------------------------------
 */
int
curlShareObjCmd (ClientData clientData, Tcl_Interp* interp,
                 int objc,Tcl_Obj* const objv[]) {

    struct shcurlObjData*     shcurlData = (struct shcurlObjData *)clientData;
    CURLSH*                   shcurlHandle = shcurlData->shandle;
    int                       tableIndex;
    int                       dataIndex;
    int                       dataToLock=0;

    if (objc<2) {
        Tcl_WrongNumArgs(interp,1,objv,"option arg ?arg?");
        return TCL_ERROR;
    }

    if (Tcl_GetIndexFromObj(interp, objv[1], shareCmd, "option",TCL_EXACT,&tableIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }

    switch(tableIndex) {
        case 0:
        case 1:
            if (objc != 3) {
                Tcl_WrongNumArgs(interp,2,objv,"arg");
                return TCL_ERROR;
            }
            if (Tcl_GetIndexFromObj(interp, objv[2], lockData,
                                    "data to lock ",TCL_EXACT,&dataIndex) == TCL_ERROR) {
                return TCL_ERROR;
            }
            switch (dataIndex) {
                case 0:
                    dataToLock = CURL_LOCK_DATA_COOKIE;
                    break;
                case 1:
                    dataToLock = CURL_LOCK_DATA_DNS;
                    break;
            }
            if (tableIndex == 0) {
                curl_share_setopt(shcurlHandle, CURLSHOPT_SHARE,   dataToLock);
            } else {
                curl_share_setopt(shcurlHandle, CURLSHOPT_UNSHARE, dataToLock);
            }
            break;
        case 2:
            if (objc != 2) {
                Tcl_WrongNumArgs(interp,2,objv,"");
                return TCL_ERROR;
            }
            if (shcurlData->users != NULL) {
                Tcl_SetObjResult(interp,
                    Tcl_NewStringObj("Share handle is still attached to one or more easy handles.", -1));
                return TCL_ERROR;
            }
            Tcl_DeleteCommandFromToken(interp,shcurlData->tcl_cmd_token);
            break;
    }
    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlCleanUpShareCmd --
 *
 *   This procedure is invoked when curl share handle is deleted.
 *
 * Results:
 *   A standard Tcl result.
 *
 * Side effects:
 *   Cleans the curl share handle and frees the memory.
 *
 *----------------------------------------------------------------------
 */
int
curlCleanUpShareCmd(ClientData clientData) {
    struct shcurlObjData*     shcurlData=(struct shcurlObjData *)clientData;
    CURLSH*                   shcurlHandle=shcurlData->shandle;
    struct curlObjData*       curlData = shcurlData->users;

    while (curlData != NULL) {
        struct curlObjData* next = curlData->nextSharedHandle;

        curlData->tcl_cmd_shared_token = NULL;
        curlData->nextSharedHandle = NULL;
        if (curlData->curl != NULL) {
            curl_easy_setopt(curlData->curl, CURLOPT_SHARE, NULL);
        }
        curlData = next;
    }

    curl_share_cleanup(shcurlHandle);
    Tcl_Free((char *)shcurlData);

    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlErrorStrings --
 *
 *  All the commands to return the error string from the error code have
 *  this function in common.
 *
 * Results:
 *  '0': All went well.
 *  '1': The error code didn't make sense.
 *----------------------------------------------------------------------
 */
int
curlErrorStrings (Tcl_Interp* interp, Tcl_Obj* const objv,int type) {

    Tcl_Obj*               resultPtr;
    int                    errorCode;

    if (Tcl_GetIntFromObj(interp,objv,&errorCode)) {
        resultPtr=Tcl_ObjPrintf("Invalid error code: %s",Tcl_GetString(objv));
        Tcl_SetObjResult(interp,resultPtr);
        return 1;
    }
    switch(type) {
        case 0:
            resultPtr=Tcl_NewStringObj(curl_easy_strerror(errorCode),-1);
            break;
        case 1:
            resultPtr=Tcl_NewStringObj(curl_share_strerror(errorCode),-1);
            break;
        case 2:
            resultPtr=Tcl_NewStringObj(curl_multi_strerror(errorCode),-1);
            break;
        default:
            resultPtr=Tcl_NewStringObj("You're kidding,right?",-1);
    }
    Tcl_SetObjResult(interp,resultPtr);

    return 0;
}

/*
 *----------------------------------------------------------------------
 *
 * curlEasyStringError --
 *
 *  This function is invoked to process the "curl::easystrerror" Tcl command.
 *  It will return a string with an explanation of the error code given.
 *
 * Results:
 *  A standard Tcl result.
 *
 * Side effects:
 *  The interpreter will contain as a result the string with the error
 *  message.
 *
 *----------------------------------------------------------------------
 */
int
curlEasyStringError (ClientData clientData, Tcl_Interp* interp,
                     int objc,Tcl_Obj* const objv[]) {

    if (objc<2) {
        Tcl_WrongNumArgs(interp,1,objv,"errorCode");
        return TCL_ERROR;
    }

    if (curlErrorStrings(interp,objv[1],0)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlShareStringError --
 *
 *  This function is invoked to process the "curl::sharestrerror" Tcl command.
 *  It will return a string with an explanation of the error code given.
 *
 * Results:
 *  A standard Tcl result.
 *
 * Side effects:
 *  The interpreter will contain as a result the string with the error
 *  message.
 *
 *----------------------------------------------------------------------
 */
int
curlShareStringError (ClientData clientData, Tcl_Interp* interp,
        int objc,Tcl_Obj* const objv[]) {

    if (objc<2) {
        Tcl_WrongNumArgs(interp,1,objv,"errorCode");
        return TCL_ERROR;
    }

    if (curlErrorStrings(interp,objv[1],1)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * curlMultiStringError --
 *
 *  This function is invoked to process the "curl::multirerror" Tcl command.
 *  It will return a string with an explanation of the error code given.
 *
 * Results:
 *  A standard Tcl result.
 *
 * Side effects:
 *  The interpreter will contain as a result the string with the error
 *  message.
 *
 *----------------------------------------------------------------------
 */
int
curlMultiStringError (ClientData clientData, Tcl_Interp* interp,
        int objc,Tcl_Obj* const objv[]) {

    if (objc<2) {
        Tcl_WrongNumArgs(interp,1,objv,"errorCode");
        return TCL_ERROR;
    }

    if (curlErrorStrings(interp,objv[1],2)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}
