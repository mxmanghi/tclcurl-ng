/*
 * curl_setopts.c --
 *
 * Central CLI option management. 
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
 *
 * Portions of this file were drafted or revised with AI assistance
 * under the direction and review of Massimo Manghi.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "tclcurl.h"
#include "curl_setopts.h"

#ifndef TCL_UNUSED
#define TCL_UNUSED(x) (void)(x)
#endif

/*
 * The optionTable array is built straight from the X-macro
 * table data defined in curl_setopts.h
 */

const static char* optionTable[] = {
#define TCLCURLOPT_OPTION_ENTRY(option, optname, configname, handler, curlopt, message) optname,
    TCLCURL_OPTION_LIST(TCLCURLOPT_OPTION_ENTRY)
#undef TCLCURLOPT_OPTION_ENTRY
    (char *)NULL
};

const static char* gssapidelegation[] = {
    "flag", "policyflag", (char *) NULL
};

const static char* postredir[] = {
    "301", "302", "303", "all", (char *)NULL
};

const static char* sshauthtypes[] = {
    "publickey", "password", "host", "keyboard", "any", (char *)NULL
};

const static char* ftpfilemethod[] = {
    "default", "multicwd", "nocwd", "singlecwd", (char *)NULL
};

const static char* sslversion[] = {
    "default", "tlsv1", "sslv2", "sslv3", "tlsv1_0", "tlsv1_1", "tlsv1_2", "tlsv1_3",
    "maxdefault", "maxtlsv1_0", "maxtlsv1_1", "maxtlsv1_2", "maxtlsv1_3", (char *)NULL
};

const static char* ftpsslauth[] = {
    "default", "ssl", "tls", (char *)NULL
};

const static char* ipresolve[] = {
    "whatever", "v4", "v6", (char *)NULL
};

const static char* httpAuthMethods[] = {
    "basic", "digest", "digestie", "gssnegotiate", "ntlm", "any", "anysafe", "ntlmwb", "bearer", (char *)NULL
};

const static char* proxyTypeTable[] = {
    "http", "http1.0", "socks4", "socks4a", "socks5", "socks5h", (char *)NULL
};

const static char* encodingTable[] = {
    "identity", "deflated", "all", (char *)NULL
};

const static char* netrcTable[] = {
    "optional", "ignored", "required", (char *)NULL
};

CONST static char*   httpVersionTable[] = {
    "none",                 /* CURL_HTTP_VERSION_NONE */
    "1.0",                  /* CURL_HTTP_VERSION_1_0  */
    "1.1",                  /* CURL_HTTP_VERSION_1_1  */
    "2.0",                  /* CURL_HTTP_VERSION_2_0  */
    "2TLS",                 /* CURL_HTTP_VERSION_2TLS */
    "2_PRIOR_KNOWLEDGE",    /* CURL_HTTP_VERSION_2_PRIOR_KNOWLEDGE */
    (char *)NULL
};

const static char* timeCond[] = {
    "ifmodsince", "ifunmodsince", (char *)NULL
};

/*
 *----------------------------------------------------------------------
 *
 * curlSetOptsTransfer --
 *
 *  This procedure is invoked when the user invokes the 'setopt'
 *  command, it is used to set the 'curl' options 
 *
 *  Parameter:
 *    interp: Pointer to the interpreter we are using.
 *    curlHandle: the curl handle for which the option is set.
 *    objc and objv: The usual in Tcl.
 *
 * Results:
 *  A standard Tcl result.
 *----------------------------------------------------------------------
 */
int
curlSetOptsTransfer(Tcl_Interp* interp,struct curlObjData* curlData,int objc,Tcl_Obj* const objv[]) {
    int optionTableIndex;

    if (Tcl_GetIndexFromObj(interp,objv[2],optionTable,"option",TCL_EXACT,&optionTableIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }

    return TclCurl_SetOpts (interp,curlData,objv[3],optionTableIndex);
}

/*
 *----------------------------------------------------------------------
 *
 * curlConfigTransfer --
 *
 *  This procedure is invoked by the user command 'configure', it reads 
 *  the options passed by the user to configure a transfer, and passes
 *  then, one by one to 'curlSetOpts'.
 *
 *  Parameter:
 *      interp: Pointer to the interpreter we are using.
 *      curlHandle: the curl handle for which the option is set.
 *      objc and objv: The usual in Tcl.
 *
 * Results:
 *  A standard Tcl result.
 *----------------------------------------------------------------------
 */
int
curlConfigTransfer(Tcl_Interp* interp, struct curlObjData* curlData,
                   int objc, Tcl_Obj* const objv[]) {

    int      configOptionIndex;
    int      i;
    int      j;
    Tcl_Obj* resultPtr;

    for (i = 2,j = 3;i < objc; i = i+2, j = j+2) {
        if (Tcl_GetIndexFromObj(interp, objv[i],
                                configTable, "option", TCL_EXACT, &configOptionIndex) == TCL_ERROR) {
            return TCL_ERROR;
        }
        if (i == objc-1) {
            resultPtr=Tcl_ObjPrintf("Empty value for %s",configTable[configOptionIndex]);
            Tcl_SetObjResult(interp,resultPtr);            
            return TCL_ERROR;
        }
        if (TclCurl_SetOpts(interp,curlData,objv[j],configOptionIndex)==TCL_ERROR) {
            return TCL_ERROR;
        }
    }
    return TCL_OK;
}

/*
 *----------------------------------------------------------------------
 *
 * SetoptInt --
 *
 *   Sets the curl options that require an int
 *
 * Parameters:
 *   interp: The interpreter we are working with.
 *   curlHandle: and the curl handle
 *   opt: the option to set
 *   tclObj: The Tcl with the value for the option.
 *
 * Results:
 *  0 if all went well.
 *  1 in case of error.
 *
 *----------------------------------------------------------------------
 */
static int
SetoptInt(Tcl_Interp* interp,CURL* curlHandle,CURLoption opt,
        int configOptionIndex,Tcl_Obj* tclObj) {
    int intNumber;

    if (Tcl_GetIntFromObj(interp,tclObj,&intNumber)) {
        curlErrorSetOpt(interp,configTable,configOptionIndex,Tcl_GetString(tclObj));
        return 1;
    }
    if (curl_easy_setopt(curlHandle,opt,intNumber)) {
        curlErrorSetOpt(interp,configTable,configOptionIndex,Tcl_GetString(tclObj));
        return 1;
    }
    return 0;
}

/*
 *----------------------------------------------------------------------
 *
 * SetoptLong --
 *
 *  Set the curl options that require a long
 *
 * Parameters:
 *  interp: The interpreter we are working with.
 *  curlHandle: and the curl handle
 *  opt: the option to set
 *  tclObj: The Tcl with the value for the option.
 *
 * Results:
 *  0 if all went well.
 *  1 in case of error.
 *
 *----------------------------------------------------------------------
 */
static int
SetoptLong(Tcl_Interp* interp,CURL* curlHandle,CURLoption opt,int configOptionIndex,Tcl_Obj* tclObj) {
    long longNumber;

    if (Tcl_GetLongFromObj(interp,tclObj,&longNumber)) {
        curlErrorSetOpt(interp,configTable,configOptionIndex,Tcl_GetString(tclObj));
        return 1;
    }
    if (curl_easy_setopt(curlHandle,opt,longNumber)) {
        curlErrorSetOpt(interp,configTable,configOptionIndex,Tcl_GetString(tclObj));
        return 1;
    }

    return 0;
}

/*
 *----------------------------------------------------------------------
 *
 * curlSetoptCurlOffT --
 *
 *  Set the curl options that require a curl_off_t
 *
 * Parameters:
 *  interp: The interpreter we are working with.
 *  curlHandle: and the curl handle
 *  opt: the option to set
 *  tclObj: The Tcl with the value for the option.
 *
 * Results:
 *  0 if all went well.
 *  1 in case of error.
 *
 *----------------------------------------------------------------------
 */
int
SetoptCurlOffT(Tcl_Interp* interp,CURL* curlHandle,CURLoption opt,
        int configOptionIndex,Tcl_Obj* tclObj) {
    Tcl_WideInt wideNumber;

    if (Tcl_GetWideIntFromObj(interp,tclObj,&wideNumber)) {
        curlErrorSetOpt(interp,configTable,configOptionIndex,Tcl_GetString(tclObj));
        return 1;
    }

    if (curl_easy_setopt(curlHandle,opt,(curl_off_t)wideNumber)) {
        curlErrorSetOpt(interp,configTable,configOptionIndex,Tcl_GetString(tclObj));
        return 1;
    }

    return 0;
}

/*
 *----------------------------------------------------------------------
 *
 * SetoptChar --
 *
 *  Set the curl options that require a string
 *
 * Parameters:
 *  interp: The interpreter we are working with.
 *  curlHandle: and the curl handle
 *  opt: the option to set
 *  tclObj: The Tcl with the value for the option.
 *
 * Results:
 *  0 if all went well.
 *  1 in case of error.
 *
 *----------------------------------------------------------------------
 */
static int
SetoptChar(Tcl_Interp* interp,CURL* curlHandle,
           CURLoption opt,int configOptionIndex,Tcl_Obj* tclObj) {
    char* optionPtr;

    optionPtr=curlstrdup(Tcl_GetString(tclObj));
    if (curl_easy_setopt(curlHandle,opt,optionPtr)) {
        curlErrorSetOpt(interp,configTable,configOptionIndex,optionPtr);
        Tcl_Free(optionPtr);
        return 1;
    }
    Tcl_Free(optionPtr);
    return 0;
}

/*
 *----------------------------------------------------------------------
 *
 * SetoptBlob --
 *
 *	Set the curl options that require a blob
 *
 * Parameters:
 *	interp: The interpreter we are working with.
 *	curlHandle: and the curl handle
 *	opt: the option to set
 *	tclObj: The Tcl with the value for the option.
 *
 * Results:
 *	0 if all went well.
 *	1 in case of error.
 *
 *----------------------------------------------------------------------
 */
static int
SetoptBlob(Tcl_Interp* interp,CURL* curlHandle,
        CURLoption opt,int configOptionIndex,Tcl_Obj* tclObj) {
    struct curl_blob   optionBlob;
    Tcl_Size           len;

    CURLcode curlcode;

    optionBlob.data = Tcl_GetByteArrayFromObj(tclObj,&len);
    if (!TclCurl_TclSize2SizeT(len,&optionBlob.len)) {
        curlErrorSetOpt(interp,configTable,configOptionIndex,"inconsistent blob size");
        return 1;
    }
    optionBlob.flags = CURL_BLOB_COPY;
    curlcode = curl_easy_setopt(curlHandle,opt,&optionBlob);
    if (curlcode != CURLE_OK) {
        curlErrorSetOpt(interp,configTable,configOptionIndex,curl_easy_strerror(curlcode));
        return 1;
    }
    return 0;
}

/*
 *----------------------------------------------------------------------
 *
 * SetoptSHandle --
 *
 *  Set the curl options that require a share handle (there is only
 *  one but you never know.
 *
 * Parameters:
 *  interp: The interpreter we are working with.
 *  curlHandle: the curl handle
 *  opt: the option to set
 *  tclObj: The Tcl with the value for the option.
 *
 * Results:
 *  0 if all went well.
 *  1 in case of error.
 *
 *----------------------------------------------------------------------
 */
int
SetoptSHandle(Tcl_Interp* interp,struct curlObjData* curlData,
        CURLoption opt,int configOptionIndex,Tcl_Obj* tclObj) {
    char*                    shandleName;
    Tcl_CmdInfo*             infoPtr=(Tcl_CmdInfo *)Tcl_Alloc(sizeof(Tcl_CmdInfo));
    struct shcurlObjData*    shandleDataPtr;
    CURL*                    curlHandle = curlData->curl;

    shandleName=Tcl_GetString(tclObj);
    if (Tcl_GetCommandInfo(interp,shandleName,infoPtr) == 0) {
        Tcl_Free((char *)infoPtr);
        return 1;
    }
    shandleDataPtr=(struct shcurlObjData *)(infoPtr->objClientData);
    if (curl_easy_setopt(curlHandle,opt,shandleDataPtr->shandle)) {
        Tcl_Free((char *)infoPtr);
        curlErrorSetOpt(interp,configTable,configOptionIndex,shandleName);
        return 1;
    }
    Tcl_Free((char *)infoPtr);

    if (curlData->tcl_cmd_shared_token != shandleDataPtr->tcl_cmd_token) {
        curlDetachShareHandle(curlData);
        curlData->tcl_cmd_shared_token = shandleDataPtr->tcl_cmd_token;
        curlData->nextSharedHandle = shandleDataPtr->users;
        shandleDataPtr->users = curlData;
    }

    return 0;
}

/*
 *----------------------------------------------------------------------
 *
 * TclCurl option dispatch --
 *
 *  These procedures take care of setting the transfer options.
 *
 * Results:
 *  A standard Tcl result.
 *----------------------------------------------------------------------
 */

#define TCLCURL_OPT_HANDLER(handler) handler(TclCurlOptsArgs* args);

static int TCLCURL_OPT_HANDLER(TclCurl_HandleSetoptChar)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleSetoptInt)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleSetoptLong)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleSetoptCurlOffT)
static int TCLCURL_OPT_HANDLER(TclCurl_HandlePostFields)
static int TCLCURL_OPT_HANDLER(TclCurl_HandlePostFieldSize)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleSetoptSHandle)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleOutFile)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleReadData)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleNetrc)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleTransferText)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleMute)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleErrorBuffer)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleList)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleSslVersion)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleSslOptions)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleWriteHeader)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleTimeCondition)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleStderrFile)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleHeaderVar)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleBodyVar)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleProgressProc)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleCancelTransVarName)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleWriteProc)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleCompletionProc)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleReadProc)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleHttpVersion)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleDebugProc)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleEncoding)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleProxyType)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleCommand)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleHttpAuth)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleProxyAuth)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleIpResolve)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleFtpSsl)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleObsolete)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleFtpSslAuth)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleFtpFileMethod)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleSshAuthTypes)
static int TCLCURL_OPT_HANDLER(TclCurl_HandlePostRedir)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleProtocolMask)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleFtpSslCcc)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleSshKeyFunction)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleChunkBgnProc)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleChunkBgnVar)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleChunkEndProc)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleFnmatchProc)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleGssApiDelegation)
static int TCLCURL_OPT_HANDLER(TclCurl_HandleSetoptBlob)
       int TCLCURL_OPT_HANDLER(TclCurl_HandleHttpPost)

#ifdef CURL_PRE_8_22_0_DEPR
const static char* tlsauth[] = { "none", "srp", (char *)NULL };
static int TCLCURL_OPT_HANDLER(TclCurl_HandleTlsAuthType)
#endif


#undef TCLCURL_OPT_HANDLER

static const TclCurlOptionDef curlOptionDefs[] = {
#define TCLCURLOPT_DEF_ENTRY(option, optname, configname, handler, curlopt, message) \
    [option] = { optname, configname, handler, curlopt, message },
    TCLCURL_OPTION_LIST(TCLCURLOPT_DEF_ENTRY)
#undef TCLCURLOPT_DEF_ENTRY
};

/*
 *----------------------------------------------------------------------
 *
 * TclCurl_SetOpts --
 *
 *  This procedure takes care of setting the transfer options.
 *
 * Parameter:
 *    interp: Pointer to the interpreter we are using.
 *    curlHandle: The curl handle for which the option is set.
 *    objv: A pointer to the object where the data to set is stored.
 *    curlOptsIndex: The index of the option in the TclCurl option table.
 *
 * Results:
 *  A standard Tcl result.
 *
 *----------------------------------------------------------------------
 */

int
TclCurl_SetOpts (Tcl_Interp* interp,struct curlObjData* curlData,Tcl_Obj* const objv,int curlOptsIndex)
{
    if (curlOptsIndex < 0 || curlOptsIndex >= TCLCURLOPT_COUNT) {
        return TCL_ERROR;
    }
    TclCurlOptsArgs args = {
        .interp        = interp,
        .curlData      = curlData,
        .objv          = objv,
        .curlOptsIndex = curlOptsIndex,
        .def           = &curlOptionDefs[curlOptsIndex]
    };

    return curlOptionDefs[curlOptsIndex].handler(&args);
}

static int
TclCurl_HandleSetoptChar (TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    if (SetoptChar(args->interp,curlHandle,args->def->curlOpt,args->curlOptsIndex,args->objv)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleSetoptInt (TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    if (SetoptInt(args->interp, curlHandle, args->def->curlOpt, args->curlOptsIndex, args->objv)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleSetoptLong (TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    if (SetoptLong(args->interp,curlHandle,args->def->curlOpt,args->curlOptsIndex,args->objv)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleSetoptCurlOffT (TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    if (SetoptCurlOffT(args->interp,curlHandle,args->def->curlOpt,args->curlOptsIndex,args->objv)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandlePostFields (TclCurlOptsArgs* args)
{
    TclCurlPostData* post = tclcurl_post_get(args->curlData);
    Tcl_Free(post->fields);
    post->fields = curlstrdup(Tcl_GetString(args->objv));
    return TCL_OK;
}

static int
TclCurl_HandlePostFieldSize (TclCurlOptsArgs* args)
{
    Tcl_WideInt wideNumber;

    if (Tcl_GetWideIntFromObj(args->interp,args->objv,&wideNumber)) {
        curlErrorSetOpt(args->interp,configTable,args->curlOptsIndex,Tcl_GetString(args->objv));
        return TCL_ERROR;
    }

    tclcurl_post_get(args->curlData)->fieldSize = (curl_off_t) wideNumber;
    return TCL_OK;
}

static int
TclCurl_HandleSetoptSHandle(TclCurlOptsArgs* args)
{
    if (SetoptSHandle(args->interp, args->curlData, args->def->curlOpt, args->curlOptsIndex, args->objv)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

static void
tclcurl_string_set(char** slot, char* value)
{
    Tcl_Free(*slot);
    *slot = curlstrdup(value);
}

static TclCurlCallbacks*
tclcurl_callbacks_get(struct curlObjData* data)
{
    if (!data->callbacks) {
        data->callbacks = (TclCurlCallbacks *)Tcl_Alloc(sizeof(*data->callbacks));
        memset(data->callbacks, 0, sizeof(*data->callbacks));
    }
    return data->callbacks;
}

static TclCurlWildcard*
tclcurl_wildcard_get(struct curlObjData* data)
{
    if (!data->wildcard) {
        data->wildcard = (TclCurlWildcard *)Tcl_Alloc(sizeof(*data->wildcard));
        memset(data->wildcard, 0, sizeof(*data->wildcard));
    }
    return data->wildcard;
}

static int
TclCurl_HandleOutFile(TclCurlOptsArgs* args)
{
    struct curlObjData* data = args->curlData;
    char* name = Tcl_GetString(args->objv);

    if (!*name || !strcmp(name, "stdout")) {
        name = NULL;
    }
    tclcurl_file_set(&data->outFile, name, TCLCURL_FILE_WRITE);
    tclcurl_body_set(data, NULL);
    if (data->callbacks) tclcurl_string_set(&data->callbacks->writeProc, NULL);
    curl_easy_setopt(data->curl, CURLOPT_WRITEFUNCTION, NULL);
    curl_easy_setopt(data->curl, CURLOPT_WRITEDATA, stdout);
    return TCL_OK;
}

static int
TclCurl_HandleReadData(TclCurlOptsArgs* args)
{
    struct curlObjData* data = args->curlData;
    char* name = Tcl_GetString(args->objv);

    if (!*name || !strcmp(name, "stdin")) {
        name = NULL;
    }
    tclcurl_file_set(&data->inFile, name, TCLCURL_FILE_READ);
    if (data->callbacks) tclcurl_string_set(&data->callbacks->readProc, NULL);
    curl_easy_setopt(data->curl, CURLOPT_READFUNCTION, NULL);
    curl_easy_setopt(data->curl, CURLOPT_READDATA, stdin);
    return TCL_OK;
}

static int
TclCurl_HandleNetrc(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    int  netrcIndex;

    if (Tcl_GetIndexFromObj(args->interp,args->objv,netrcTable,"netrc option",TCL_EXACT,&netrcIndex) == TCL_ERROR) {
        return TCL_ERROR;
    }
    if (curl_easy_setopt(curlHandle,CURLOPT_NETRC,netrcIndex)) {
        curlErrorSetOpt(args->interp,configTable,args->curlOptsIndex,netrcTable[netrcIndex]);
        return 1;
    }
    return TCL_OK;
}

static int
TclCurl_HandleTransferText(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    if (SetoptInt(args->interp, curlHandle, args->def->curlOpt, args->curlOptsIndex, args->objv)) {
        return TCL_ERROR;
    }
    Tcl_GetIntFromObj(args->interp,args->objv,&args->curlData->transferText);
    return TCL_OK;
}

static int
TclCurl_HandleMute(TclCurlOptsArgs* args)
{
    TCL_UNUSED(args);
    return TCL_OK;
}

static int
TclCurl_HandleErrorBuffer(TclCurlOptsArgs* args)
{
    return tclcurl_errorbuffer_set(args->curlData, Tcl_GetString(args->objv));
}

/* At most one entry per configured list option. libcurl borrows its values. */
struct TclCurlLists {
    CURLoption          option;
    struct curl_slist*  values;
    TclCurlLists*       next;
};

void
tclcurl_lists_free(TclCurlLists* lists)
{
    while (lists) {
        TclCurlLists* next = lists->next;
        curl_slist_free_all(lists->values);
        Tcl_Free((char *)lists);
        lists = next;
    }
}

/* Consume values even on error. Keep the old list until libcurl accepts
 * its replacement, so a failed configure leaves the handle usable. */
static int
tclcurl_list_set(struct curlObjData* data, CURLoption option, struct curl_slist* values)
{
    TclCurlLists** slot = &data->lists;
    TclCurlLists* entry;

    if (curl_easy_setopt(data->curl, option, values) != CURLE_OK) {
        curl_slist_free_all(values);
        return TCL_ERROR;
    }
    while (*slot && (*slot)->option != option) {
        slot = &(*slot)->next;
    }
    entry = *slot;
    if (entry) {
        curl_slist_free_all(entry->values);
        if (!values) {
            *slot = entry->next;
            Tcl_Free((char *)entry);
            return TCL_OK;
        }
    } else if (values) {
        entry = (TclCurlLists *)Tcl_Alloc(sizeof(*entry));
        entry->option = option;
        entry->next = NULL;
        *slot = entry;
    }
    if (entry) entry->values = values;
    return TCL_OK;
}

int
tclcurl_lists_copy(struct curlObjData* data, const TclCurlLists* lists)
{
    for (; lists; lists = lists->next) {
        struct curl_slist* copy = NULL;
        struct curl_slist* item;
        for (item = lists->values; item; item = item->next) {
            struct curl_slist* next = curl_slist_append(copy, item->data);
            if (!next) {
                curl_slist_free_all(copy);
                return TCL_ERROR;
            }
            copy = next;
        }
        if (tclcurl_list_set(data, lists->option, copy) != TCL_OK) return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleList(TclCurlOptsArgs* args)
{
    struct curl_slist* values = NULL;
    if (SetoptsList(args->interp, &values, args->objv) ||
            tclcurl_list_set(args->curlData, args->def->curlOpt, values) != TCL_OK) {
        curlErrorSetOpt(args->interp, configTable, args->curlOptsIndex, args->def->errorMessage);
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleSslVersion(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj* tmpObjPtr;
    long longNumber=0;
    int  sslVersionIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, sslversion,
        "sslversion ",TCL_EXACT,&sslVersionIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    switch(sslVersionIndex) {
        case 0:
            longNumber=CURL_SSLVERSION_DEFAULT;
            break;
        case 1:
            longNumber=CURL_SSLVERSION_TLSv1;
            break;
        case 2:
            longNumber=CURL_SSLVERSION_SSLv2;
            break;
        case 3:
            longNumber=CURL_SSLVERSION_SSLv3;
            break;
        case 4:
            longNumber=CURL_SSLVERSION_TLSv1_0;
            break;
        case 5:
            longNumber=CURL_SSLVERSION_TLSv1_1;
            break;
        case 6:
            longNumber=CURL_SSLVERSION_TLSv1_2;
            break;
        case 7:
            longNumber=CURL_SSLVERSION_TLSv1_3;
            break;
        case 8:
            longNumber=CURL_SSLVERSION_MAX_DEFAULT;
            break;
        case 9:
            longNumber=CURL_SSLVERSION_MAX_TLSv1_0;
            break;
        case 10:
            longNumber=CURL_SSLVERSION_MAX_TLSv1_1;
            break;
        case 11:
            longNumber=CURL_SSLVERSION_MAX_TLSv1_2;
            break;
        case 12:
            longNumber=CURL_SSLVERSION_MAX_TLSv1_3;
    }
    tmpObjPtr=Tcl_NewLongObj(longNumber);
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptLong(args->interp,curlHandle,CURLOPT_SSLVERSION,
                args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);
    return TCL_OK;
}

/* Headers and diagnostics accept either standard output stream. */
static FILE*
tclcurl_file_output(TclCurlFile** slot, char* name)
{
    FILE* stream = stderr;

    if (!strcmp(name, "stdout")) {
        stream = stdout;
        name = NULL;
    } else if (!*name || !strcmp(name, "stderr")) {
        name = NULL;
    }
    tclcurl_file_set(slot, name, TCLCURL_FILE_WRITE | TCLCURL_FILE_TEXT);
    return stream;
}

/* Without a header callback libcurl may invoke the Tcl body callback
 * with the header stream as its client data. */
static size_t
tclcurl_file_write(char* ptr, size_t size, size_t count, void* stream)
{
    return fwrite(ptr, 1, size * count, (FILE *)stream);
}

static int
TclCurl_HandleWriteHeader(TclCurlOptsArgs* args)
{
    struct curlObjData* data = args->curlData;
    FILE* stream = tclcurl_file_output(&data->headerFile, Tcl_GetString(args->objv));

    tclcurl_string_set(&data->headerVar, NULL);
    curl_easy_setopt(data->curl, CURLOPT_HEADERFUNCTION, tclcurl_file_write);
    curl_easy_setopt(data->curl, CURLOPT_HEADERDATA, stream);
    return TCL_OK;
}

static int
TclCurl_HandleTimeCondition(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    long longNumber=0;
    int  timeConditionIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, timeCond,
        "time cond option",TCL_EXACT, &timeConditionIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    if (timeConditionIndex==0) {
        longNumber=CURL_TIMECOND_IFMODSINCE;
    } else {
        longNumber=CURL_TIMECOND_IFUNMODSINCE;
    }
    if (curl_easy_setopt(curlHandle,CURLOPT_TIMECONDITION,longNumber)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleStderrFile(TclCurlOptsArgs* args)
{
    struct curlObjData* data = args->curlData;
    FILE* stream = tclcurl_file_output(&data->stderrFile, Tcl_GetString(args->objv));

    curl_easy_setopt(data->curl, CURLOPT_STDERR, stream);
    return TCL_OK;
}

static int
TclCurl_HandleHeaderVar(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    tclcurl_file_free(&args->curlData->headerFile);
    if (curl_easy_setopt(curlHandle,CURLOPT_HEADERFUNCTION,curlHeaderReader)) {
        return TCL_ERROR;
    }
    Tcl_Free(args->curlData->headerVar);

    args->curlData->headerVar = curlstrdup(Tcl_GetString(args->objv));
    if (curl_easy_setopt(curlHandle,CURLOPT_HEADERDATA,(FILE *)args->curlData)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleBodyVar(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    tclcurl_body_set(args->curlData, Tcl_GetString(args->objv));
    if (args->curlData->callbacks) {
        tclcurl_string_set(&args->curlData->callbacks->writeProc, NULL);
    }
    tclcurl_file_free(&args->curlData->outFile);
    if (curl_easy_setopt(curlHandle,CURLOPT_WRITEFUNCTION,curlBodyReader)) {
        return TCL_ERROR;
    }
    if (curl_easy_setopt(curlHandle,CURLOPT_WRITEDATA,args->curlData)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleProgressProc(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    TclCurlCallbacks* callbacks = tclcurl_callbacks_get(args->curlData);
    Tcl_Obj* prefix = NULL;
    CURLcode code = CURLE_OK;

    if (TclCurl_SetCallbackPrefix(args->interp, &prefix, args->objv) != TCL_OK)
        return TCL_ERROR;
    if (prefix)
        code = curl_easy_setopt(curlHandle, CURLOPT_XFERINFODATA, args->curlData);
    if (code == CURLE_OK)
        code = curl_easy_setopt(curlHandle, CURLOPT_XFERINFOFUNCTION,
                prefix ? curlProgressCallback : NULL);
    if (code != CURLE_OK) {
        if (prefix) Tcl_DecrRefCount(prefix);
        Tcl_SetObjResult(args->interp, Tcl_NewStringObj(curl_easy_strerror(code), -1));
        return TCL_ERROR;
    }
    if (callbacks->progressProc) Tcl_DecrRefCount(callbacks->progressProc);
    callbacks->progressProc = prefix;
    return TCL_OK;
}

static int
TclCurl_HandleCancelTransVarName(TclCurlOptsArgs* args)
{
    return tclcurl_cancel_set(args->curlData, Tcl_GetString(args->objv));
}

/* An empty list clears the prefix. Validate before replacing the old one. */
int
TclCurl_SetCallbackPrefix(Tcl_Interp* interp, Tcl_Obj** slot, Tcl_Obj* value)
{
    Tcl_Size length;
    if (Tcl_ListObjLength(interp, value, &length) != TCL_OK) return TCL_ERROR;
    if (length) Tcl_IncrRefCount(value);
    if (*slot) Tcl_DecrRefCount(*slot);
    *slot = length ? value : NULL;
    return TCL_OK;
}

static int
TclCurl_HandleCompletionProc(TclCurlOptsArgs* args)
{
    TclCurlCallbacks* callbacks = tclcurl_callbacks_get(args->curlData);
    return TclCurl_SetCallbackPrefix(args->interp, &callbacks->completionProc, args->objv);
}

static int
TclCurl_HandleWriteProc(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    tclcurl_body_set(args->curlData, NULL);
    tclcurl_string_set(&tclcurl_callbacks_get(args->curlData)->writeProc, Tcl_GetString(args->objv));
    tclcurl_file_free(&args->curlData->outFile);
    if (curl_easy_setopt(curlHandle,CURLOPT_WRITEFUNCTION,curlWriteProcInvoke)) {
        curl_easy_setopt(curlHandle,CURLOPT_WRITEFUNCTION,NULL);
        return TCL_ERROR;
    }
    if (curl_easy_setopt(curlHandle,CURLOPT_WRITEDATA,args->curlData)) {
        curl_easy_setopt(curlHandle,CURLOPT_WRITEFUNCTION,NULL);
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleReadProc(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    tclcurl_string_set(&tclcurl_callbacks_get(args->curlData)->readProc, Tcl_GetString(args->objv));
    tclcurl_file_free(&args->curlData->inFile);
    if (strcmp(args->curlData->callbacks->readProc,"")) {
        if (curl_easy_setopt(curlHandle,CURLOPT_READFUNCTION,
                curlReadProcInvoke)) {
            return TCL_ERROR;
        }
    } else {
        curl_easy_setopt(curlHandle,CURLOPT_READFUNCTION,NULL);
        curl_easy_setopt(curlHandle,CURLOPT_READDATA,stdin);
        return TCL_OK;
    }
    if (curl_easy_setopt(curlHandle,CURLOPT_READDATA,args->curlData)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleHttpVersion(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    char* tmpStr = NULL;
    int httpVersionIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, httpVersionTable,
        "http version",TCL_EXACT,&httpVersionIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    if (curl_easy_setopt(curlHandle,CURLOPT_HTTP_VERSION,
                httpVersionIndex)) {
        tmpStr=curlstrdup(Tcl_GetString(args->objv));
        curlErrorSetOpt(args->interp,configTable,args->curlOptsIndex,tmpStr);
        Tcl_Free(tmpStr);
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleDebugProc(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    tclcurl_string_set(&tclcurl_callbacks_get(args->curlData)->debugProc, Tcl_GetString(args->objv));
    if (curl_easy_setopt(curlHandle,CURLOPT_DEBUGFUNCTION,
            curlDebugProcInvoke)) {
        return TCL_ERROR;
    }
    if (curl_easy_setopt(curlHandle,CURLOPT_DEBUGDATA,args->curlData)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleEncoding(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    int encodingTableIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, encodingTable,
        "encoding",TCL_EXACT,&encodingTableIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    if (encodingTableIndex==2) {
        if (curl_easy_setopt(curlHandle,CURLOPT_ACCEPT_ENCODING,"")) {
            curlErrorSetOpt(args->interp,configTable,args->curlOptsIndex,"all");
            return 1;
        }
    } else {
        if (SetoptChar(args->interp,curlHandle,CURLOPT_ACCEPT_ENCODING,args->curlOptsIndex,args->objv)) {
            return TCL_ERROR;
        }
    }
    return TCL_OK;
}

static int
TclCurl_HandleProxyType(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    int proxyTypeIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, proxyTypeTable,
        "proxy type",TCL_EXACT,&proxyTypeIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    switch(proxyTypeIndex) {
        case 0:
            curl_easy_setopt(curlHandle,CURLOPT_PROXYTYPE,
                    CURLPROXY_HTTP);
            break;
        case 1:
            curl_easy_setopt(curlHandle,CURLOPT_PROXYTYPE,
                    CURLPROXY_HTTP_1_0);
            break;
        case 2:
            curl_easy_setopt(curlHandle,CURLOPT_PROXYTYPE,
                    CURLPROXY_SOCKS4);
            break;
        case 3:
            curl_easy_setopt(curlHandle,CURLOPT_PROXYTYPE,
                    CURLPROXY_SOCKS4A);
            break;
        case 4:
            curl_easy_setopt(curlHandle,CURLOPT_PROXYTYPE,
                    CURLPROXY_SOCKS5);
            break;
        case 5:
            curl_easy_setopt(curlHandle,CURLOPT_PROXYTYPE,
                    CURLPROXY_SOCKS5_HOSTNAME);
            break;
    }
    return TCL_OK;
}

static int
TclCurl_HandleCommand(TclCurlOptsArgs* args)
{
    tclcurl_string_set(&tclcurl_callbacks_get(args->curlData)->command, Tcl_GetString(args->objv));
    return TCL_OK;
}

static int
TclCurl_HandleHttpAuth(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj* tmpObjPtr;
    long longNumber=0;
    int httpAuthMethodIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, httpAuthMethods,
        "authentication method",TCL_EXACT,&httpAuthMethodIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    args->curlData->anyAuthFlag=0;
    switch(httpAuthMethodIndex) {
        case 0:
            longNumber=CURLAUTH_BASIC;
            break;
        case 1:
            longNumber=CURLAUTH_DIGEST;
            break;
        case 2:
            longNumber=CURLAUTH_DIGEST_IE;
            break;
        case 3:
            longNumber=CURLAUTH_GSSNEGOTIATE;
            break;
        case 4:
            longNumber=CURLAUTH_NTLM;
            break;
        case 5:
            longNumber=CURLAUTH_ANY;
            args->curlData->anyAuthFlag=1;
            break;
        case 6:
            longNumber=CURLAUTH_ANYSAFE;
            break;
        case 7:
            longNumber=CURLAUTH_NTLM_WB;
            break;
        case 8:
            longNumber=CURLAUTH_BEARER;
            break;
    }
    tmpObjPtr=Tcl_NewLongObj(longNumber);
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptLong(args->interp,curlHandle,CURLOPT_HTTPAUTH
            ,args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);
    return TCL_OK;
}

static int
TclCurl_HandleProxyAuth(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj* tmpObjPtr;
    long longNumber=0;
    int proxyAuthMethodIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, httpAuthMethods,
        "authentication method",TCL_EXACT,&proxyAuthMethodIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    switch(proxyAuthMethodIndex) {
        case 8:
            Tcl_SetObjResult(args->interp,Tcl_NewStringObj(
                "Bearer authentication is not supported for proxies",-1));
            return TCL_ERROR;
        case 0:
            longNumber=CURLAUTH_BASIC;
            break;
        case 1:
            longNumber=CURLAUTH_DIGEST;
            break;
        case 2:
            longNumber=CURLAUTH_GSSNEGOTIATE;
            break;
        case 3:
            longNumber=CURLAUTH_NTLM;
            break;
        case 5:
            longNumber=CURLAUTH_ANYSAFE;
            break;
        case 4:
        default:
            longNumber=CURLAUTH_ANY;
            break;
    }
    tmpObjPtr=Tcl_NewLongObj(longNumber);
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptLong(args->interp,curlHandle,CURLOPT_PROXYAUTH
            ,args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);
    return TCL_OK;
}

static int
TclCurl_HandleIpResolve(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj* tmpObjPtr;
    long longNumber=0;
    int ipResolveIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, ipresolve,
        "ip version",TCL_EXACT,&ipResolveIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    switch(ipResolveIndex) {
        case 0:
            longNumber=CURL_IPRESOLVE_WHATEVER;
            break;
        case 1:
            longNumber=CURL_IPRESOLVE_V4;
            break;
        case 2:
            longNumber=CURL_IPRESOLVE_V6;
            break;
    }
    tmpObjPtr=Tcl_NewLongObj(longNumber);
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptLong(args->interp,curlHandle,CURLOPT_IPRESOLVE,
                   args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);
    return TCL_OK;
}

static int
TclCurl_HandleFtpSsl(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj* tmpObjPtr;
    long longNumber = TclCurl_FTPSSLMethod(args->interp,args->objv);

    if (longNumber == -1) {
        return TCL_ERROR;
    }

    tmpObjPtr=Tcl_NewLongObj(longNumber);
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptLong(args->interp,curlHandle,CURLOPT_USE_SSL,
                args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);
    return TCL_OK;
}

static int
TclCurl_HandleObsolete(TclCurlOptsArgs* args)
{
    curlErrorSetOpt(args->interp,configTable,args->curlOptsIndex,
            args->def->errorMessage ? args->def->errorMessage : "option is obsolete");
    return TCL_ERROR;
}

static int
TclCurl_HandleFtpSslAuth(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj* tmpObjPtr;
    long longNumber=0;
    int ftpSslAuthIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, ftpsslauth,
                            "ftpsslauth method ",TCL_EXACT,&ftpSslAuthIndex) == TCL_ERROR) {
        return TCL_ERROR;
    }
    switch(ftpSslAuthIndex) {
        case 0:
            longNumber=CURLFTPAUTH_DEFAULT;
            break;
        case 1:
            longNumber=CURLFTPAUTH_SSL;
            break;
        case 2:
            longNumber=CURLFTPAUTH_TLS;
            break;
    }
    tmpObjPtr=Tcl_NewLongObj(longNumber);
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptLong(args->interp,curlHandle,CURLOPT_FTPSSLAUTH,
                args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);
    return TCL_OK;
}

static int
TclCurl_HandleFtpFileMethod(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj* tmpObjPtr;
    long longNumber=0;
    int ftpFileMethodIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, ftpfilemethod,
        "ftp file method ",TCL_EXACT,&ftpFileMethodIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    switch(ftpFileMethodIndex) {
        case 0:
        case 1:
            longNumber = 1;
            break;
        case 2:
            longNumber = 2;
            break;
        case 3:
            longNumber = 3;
            break;
    }
    tmpObjPtr=Tcl_NewLongObj(longNumber);
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptLong(args->interp,curlHandle,CURLOPT_FTP_FILEMETHOD,
                args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);
    return TCL_OK;
}

static int
TclCurl_HandleSshAuthTypes(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj* tmpObjPtr;
    long longNumber=0;
    int sshAuthTypeIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, sshauthtypes,
        "ssh auth type ",TCL_EXACT,&sshAuthTypeIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }

    switch(sshAuthTypeIndex) {
        case 0:
            longNumber = CURLSSH_AUTH_PUBLICKEY;
            break;
        case 1:
            longNumber = CURLSSH_AUTH_PASSWORD;
            break;
        case 2:
            longNumber = CURLSSH_AUTH_HOST;
            break;
        case 3:
            longNumber = CURLSSH_AUTH_KEYBOARD;
            break;
        case 4:
            longNumber = CURLSSH_AUTH_ANY;
            break;
        case 5:
            longNumber = CURLSSH_AUTH_NONE;
            break;
        case 6:
            longNumber = CURLSSH_AUTH_AGENT;
            break;
        case 7:
            longNumber = CURLSSH_AUTH_DEFAULT;
            break;
    }
    tmpObjPtr=Tcl_NewLongObj(longNumber);
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptLong(args->interp,curlHandle,CURLOPT_SSH_AUTH_TYPES,
                args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);
    return TCL_OK;
}

static int
TclCurl_HandlePostRedir(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj* tmpObjPtr;
    long longNumber=0;
    int postRedirIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, postredir,
        "Postredir option ",TCL_EXACT,&postRedirIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    switch (postRedirIndex) {
        case 0:
            longNumber=CURL_REDIR_POST_301;
            break;
        case 1:
            longNumber=CURL_REDIR_POST_302;
            break;
        case 2:
            longNumber=CURL_REDIR_POST_303;
            break;
        case 3:
            longNumber=CURL_REDIR_POST_ALL;
            break;
    }
    tmpObjPtr=Tcl_NewLongObj(longNumber);
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptLong(args->interp,curlHandle,CURLOPT_POSTREDIR,args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);
    return TCL_OK;
}

static int
TclCurl_HandleProtocolMask (TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj** protocols;
    Tcl_Size protocols_c;
    Tcl_Obj* tmpObjPtr;

    if (Tcl_ListObjGetElements(args->interp,args->objv,&protocols_c,&protocols) == TCL_ERROR) {
        return TCL_ERROR;
    }

    tmpObjPtr = TclCurl_JoinList(protocols,protocols_c,",");
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptChar (args->interp,curlHandle,args->def->curlOpt,args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);

    return TCL_OK;
}

static int
TclCurl_HandleSslOptions(TclCurlOptsArgs* args)
{
    static const char* const sslOptions[] = {
        "allow_beast", "no_revoke", "no_partialchain",
        "revoke_best_effort", "native_ca", "auto_client_cert",
#if HAVE_DECL_CURLSSLOPT_EARLYDATA
        "earlydata",
#endif
        NULL
    };
    static const long sslOptionValues[] = {
        CURLSSLOPT_ALLOW_BEAST, CURLSSLOPT_NO_REVOKE,
        CURLSSLOPT_NO_PARTIALCHAIN, CURLSSLOPT_REVOKE_BEST_EFFORT,
        CURLSSLOPT_NATIVE_CA, CURLSSLOPT_AUTO_CLIENT_CERT,
#if HAVE_DECL_CURLSSLOPT_EARLYDATA
        CURLSSLOPT_EARLYDATA,
#endif
    };
    Tcl_Obj** elements;
    Tcl_Size elementCount;
    long optionMask = 0;
    CURLcode curlcode;

    if (Tcl_ListObjGetElements(args->interp,args->objv,&elementCount,&elements) != TCL_OK) {
        return TCL_ERROR;
    }
    for (Tcl_Size i = 0; i < elementCount; i++) {
        int optionIndex;
        if (Tcl_GetIndexFromObj(args->interp,elements[i],sslOptions,
                                "SSL option",TCL_EXACT,&optionIndex) != TCL_OK) {
            return TCL_ERROR;
        }
        optionMask |= sslOptionValues[optionIndex];
    }

    curlcode = curl_easy_setopt(args->curlData->curl,CURLOPT_SSL_OPTIONS,optionMask);
    if (curlcode != CURLE_OK) {
        curlErrorSetOpt(args->interp,configTable,args->curlOptsIndex,
                        curl_easy_strerror(curlcode));
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleFtpSslCcc(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj* tmpObjPtr;
    long longNumber = TclCurl_FTPClearCommandChannelOpt(args->interp,args->objv);

    if (longNumber < 0) {
        return TCL_ERROR;
    }

    tmpObjPtr = Tcl_NewLongObj(longNumber);
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptLong(args->interp,curlHandle,CURLOPT_FTP_SSL_CCC,args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);
    return TCL_OK;
}

static int
TclCurl_HandleSshKeyFunction(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    if (curl_easy_setopt(curlHandle,CURLOPT_SSH_KEYFUNCTION,curlsshkeycallback)) {
        return TCL_ERROR;
    }
    if (curl_easy_setopt(curlHandle,CURLOPT_SSH_KEYDATA,args->curlData)) {
        return TCL_ERROR;
    }
    tclcurl_string_set(&tclcurl_callbacks_get(args->curlData)->sshkeycallProc, Tcl_GetString(args->objv));
    return TCL_OK;
}

static int
TclCurl_HandleChunkBgnProc(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    tclcurl_string_set(&tclcurl_wildcard_get(args->curlData)->chunkBgnProc, Tcl_GetString(args->objv));
    if (strcmp(args->curlData->wildcard->chunkBgnProc,"")) {
        if (curl_easy_setopt(curlHandle,CURLOPT_CHUNK_BGN_FUNCTION,curlChunkBgnProcInvoke)) {
            return TCL_ERROR;
        }
    } else {
        curl_easy_setopt(curlHandle,CURLOPT_CHUNK_BGN_FUNCTION,NULL);
        return TCL_OK;
    }
    if (curl_easy_setopt(curlHandle,CURLOPT_CHUNK_DATA,args->curlData)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int
TclCurl_HandleChunkBgnVar(TclCurlOptsArgs* args)
{
    char* name = Tcl_GetString(args->objv);
    if (!*name) {
        curlErrorSetOpt(args->interp,configTable,args->curlOptsIndex,"invalid var name");
        return TCL_ERROR;
    }
    tclcurl_string_set(&tclcurl_wildcard_get(args->curlData)->chunkBgnVar, name);
    return TCL_OK;
}

static int
TclCurl_HandleChunkEndProc(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    tclcurl_string_set(&tclcurl_wildcard_get(args->curlData)->chunkEndProc, Tcl_GetString(args->objv));
    if (strcmp(args->curlData->wildcard->chunkEndProc,"")) {
        if (curl_easy_setopt(curlHandle,CURLOPT_CHUNK_DATA,args->curlData)) {
            return TCL_ERROR;
        }
        if (curl_easy_setopt(curlHandle,CURLOPT_CHUNK_END_FUNCTION,
                curlChunkEndProcInvoke)) {
            return TCL_ERROR;
        }
    } else {
        curl_easy_setopt(curlHandle,CURLOPT_CHUNK_END_FUNCTION,NULL);
        return TCL_OK;
    }
    return TCL_OK;
}

static int
TclCurl_HandleFnmatchProc(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;

    tclcurl_string_set(&tclcurl_wildcard_get(args->curlData)->fnmatchProc, Tcl_GetString(args->objv));
    if (strcmp(args->curlData->wildcard->fnmatchProc,"")) {
        if (curl_easy_setopt(curlHandle,CURLOPT_FNMATCH_FUNCTION,
                curlfnmatchProcInvoke)) {
            return TCL_ERROR;
        }
    } else {
        curl_easy_setopt(curlHandle,CURLOPT_FNMATCH_FUNCTION,NULL);
        return TCL_OK;
    }
    if (curl_easy_setopt(curlHandle,CURLOPT_FNMATCH_DATA,args->curlData)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

#ifdef CURL_PRE_8_22_0_DEPR
static int
TclCurl_HandleTlsAuthType(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj* tmpObjPtr;
    long longNumber=0;
    int tlsAuthTypeIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, tlsauth,
        "TSL auth option ",TCL_EXACT,&tlsAuthTypeIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    switch (tlsAuthTypeIndex) {
        case 0:
            longNumber=CURL_TLSAUTH_NONE;
            break;
        case 1:
            longNumber=CURL_TLSAUTH_SRP;
    }
    tmpObjPtr=Tcl_NewLongObj(longNumber);
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptLong(args->interp,curlHandle,CURLOPT_TLSAUTH_TYPE,
                args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);
    return TCL_OK;
}
#endif

static int
TclCurl_HandleGssApiDelegation(TclCurlOptsArgs* args)
{
    CURL* curlHandle = args->curlData->curl;
    Tcl_Obj* tmpObjPtr;
    long longNumber=0;
    int gssApiDelegationIndex;

    if (Tcl_GetIndexFromObj(args->interp, args->objv, gssapidelegation,
        "GSS API delegation option ",TCL_EXACT,&gssApiDelegationIndex)==TCL_ERROR) {
        return TCL_ERROR;
    }
    switch (gssApiDelegationIndex) {
        case 0:
            longNumber = CURLGSSAPI_DELEGATION_FLAG;
            break;
        case 1:
            longNumber = CURLGSSAPI_DELEGATION_POLICY_FLAG;
    }
    tmpObjPtr = Tcl_NewLongObj(longNumber);
    Tcl_IncrRefCount(tmpObjPtr);
    if (SetoptLong(args->interp,curlHandle,CURLOPT_GSSAPI_DELEGATION,
                args->curlOptsIndex,tmpObjPtr)) {
        Tcl_DecrRefCount(tmpObjPtr);
        return TCL_ERROR;
    }
    Tcl_DecrRefCount(tmpObjPtr);
    return TCL_OK;
}

static int
TclCurl_HandleSetoptBlob(TclCurlOptsArgs* args)
{
    if (SetoptBlob(args->interp,args->curlData->curl,args->def->curlOpt,
                   args->curlOptsIndex,args->objv)) {
        return TCL_ERROR;
    }
    return TCL_OK;
}
