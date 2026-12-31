/*
 * tclcurl.h --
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

#ifndef __tclcurl_h__
#define __tclcurl_h__

#if (defined(WIN32) || defined(_WIN32))
#define CURL_STATICLIB 1
#endif

#include <curl/curl.h>
#include <curl/easy.h>

#include <stdio.h>
#include <string.h>

#define _MPRINTF_REPLACE
#include <curl/mprintf.h>

#ifdef  __cplusplus
extern "C" {
#endif

#include "tclcompat.h"

/*
 * Windows needs to know which symbols to export. Unix does not.
 * BUILD_tclcurl should be undefined for Unix.
 * Actually I don't use this, but it was in TEA so I keep in case
 * I ever understand what it is for.
 */

#ifdef BUILD_TclCurl
#undef  TCL_STORAGE_CLASS
#define TCL_STORAGE_CLASS DLLEXPORT
#endif

#define TclCurlVersion PACKAGE_VERSION

typedef struct TclCurlErrorBuffer {
    char    buffer[CURL_ERROR_SIZE];
    char*   varName;  /* Tcl parses both scalar and array element names. */
} TclCurlErrorBuffer;

typedef struct TclCurlBody {
    char*   varName;
    char*   memory;
    size_t  size;
} TclCurlBody;

typedef struct TclCurlCancel {
    char*       varName;
    int         requested;
    unsigned    references;  /* One Tcl link shared by duplicate handles. */
} TclCurlCancel;

typedef struct TclCurlCallbacks {
    Tcl_Obj* progressProc;
    char*   writeProc;
    char*   readProc;
    char*   debugProc;
    char*   sshkeycallProc;
    char*   command;
    Tcl_Obj* completionProc;
} TclCurlCallbacks;

typedef struct TclCurlWildcard {
    char*   chunkBgnProc;
    char*   chunkBgnVar;
    char*   chunkEndProc;
    char*   fnmatchProc;
} TclCurlWildcard;

typedef struct TclCurlPostData	TclCurlPostData;
typedef struct TclCurlLists		TclCurlLists;

typedef enum {
    TCLCURL_IDLE = 0,
    TCLCURL_PREPARING,
    TCLCURL_EASY_RUNNING,
    TCLCURL_MULTI_ATTACHED,
    TCLCURL_DESTROYING
} TclCurlHandleState;

struct curlMultiObjData;

typedef struct TclCurlFile TclCurlFile;

enum {
    TCLCURL_FILE_READ  = 0,
    TCLCURL_FILE_WRITE = 1 << 0,
    TCLCURL_FILE_TEXT  = 1 << 1  /* Always text, independent of -transfertext. */
};

struct curlObjData {
    /* Membership holds a Tcl preservation reference until successful removal. */

    TclCurlHandleState       state;
    struct curlMultiObjData* multiOwner;
    int                      deletePending; /* Tcl command deleted; defer destruction. */

    CURL*                    curl;
    Tcl_Command              tcl_cmd_token;
    Tcl_Command              tcl_cmd_shared_token;
    struct curlObjData*      nextSharedHandle;
    Tcl_Interp*              interp;

    /* NULL unless configured with a named file. */
    TclCurlFile*             outFile;
    TclCurlFile*             inFile;
    TclCurlFile*             headerFile;
    TclCurlFile*             stderrFile;

    /* Optional state allocated by the corresponding option handlers. */
    TclCurlErrorBuffer*      errorBuffer;
    TclCurlLists*            lists;
    TclCurlPostData*         postData;
    TclCurlBody*             body;
    TclCurlCancel*           cancel;
    TclCurlWildcard*         wildcard;
    TclCurlCallbacks*        callbacks;

    char*                    headerVar;
    int                      transferText;
    int                      anyAuthFlag;
};

struct shcurlObjData {
    Tcl_Command         tcl_cmd_token;
    CURLSH*             shandle;
    struct curlObjData* users;
};

EXTERN int Tclcurl_Init(Tcl_Interp* interp);
int Tclcurl_MultiInit (Tcl_Interp* interp);

Tcl_Obj* curlCreateObjCmd(Tcl_Interp* interp,struct curlObjData*  curlData);
int curlInitObjCmd(ClientData clientData, Tcl_Interp* interp, int objc,Tcl_Obj* const objv[]);
int curlObjCmd(ClientData clientData, Tcl_Interp* interp, int objc,Tcl_Obj* const objv[]);
int curlDeleteCmd(ClientData clientData);

int curlPerform(Tcl_Interp* interp,CURL* curlHandle,struct curlObjData* curlData);

int curlSetOptsTransfer(Tcl_Interp* interp, struct curlObjData* curlData,int objc,Tcl_Obj* const objv[]);
int curlConfigTransfer(Tcl_Interp* interp, struct curlObjData* curlData,int objc,Tcl_Obj* const objv[]);
int curlDupHandle(Tcl_Interp* interp, struct curlObjData* curlData,int objc,Tcl_Obj* const objv[]);
int curlResetHandle(Tcl_Interp* interp, struct curlObjData* curlData);

int curlSetOpts(Tcl_Interp* interp, struct curlObjData* curlData,Tcl_Obj* const objv,int tableIndex);

//int SetoptInt(Tcl_Interp *interp,CURL *curlHandle,CURLoption opt,int tableIndex,Tcl_Obj *tclObj);
//int SetoptLong(Tcl_Interp *interp,CURL *curlHandle,CURLoption opt,int tableIndex,Tcl_Obj *tclObj);
//int SetoptCurlOffT(Tcl_Interp *interp,CURL *curlHandle,CURLoption opt,int tableIndex,Tcl_Obj *tclObj);
//int SetoptChar(Tcl_Interp *interp,CURL *curlHandle,CURLoption opt,int tableIndex,Tcl_Obj *tclObj);
//int SetoptBlob(Tcl_Interp *interp,CURL *curlHandle,CURLoption opt,int tableIndex,Tcl_Obj *tclObj);
int SetoptSHandle(Tcl_Interp* interp,struct curlObjData* curlData,CURLoption opt,int tableIndex,Tcl_Obj* tclObj);
int SetoptsList(Tcl_Interp* interp,struct curl_slist** slistPtr,Tcl_Obj* const objv);

//CURLcode curlGetInfo(Tcl_Interp *interp,CURL *curlHandle,int tableIndex);

/* curl_getinfo.c public interface */

int TclCurl_GetInfo (Tcl_Interp* interp,Tcl_Obj* get_info_arg,CURL* curlHandle,Tcl_Obj** resultObjPtr);

void curlFreeSpace(struct curlObjData* curlData);

void curlErrorSetOpt(Tcl_Interp* interp,const char** configTable, int option,const char* parPtr);
size_t curlHeaderReader(void* ptr,size_t size,size_t nmemb,FILE* stream);
size_t curlBodyReader(void* ptr,size_t size,size_t nmemb,FILE* curlDataPtr);

int curlProgressCallback(void* clientp,curl_off_t dltotal,curl_off_t dlnow,curl_off_t ultotal,curl_off_t ulnow);

size_t curlWriteProcInvoke(void* ptr,size_t size,size_t nmemb,FILE* curlDataPtr);
size_t curlReadProcInvoke(void* ptr,size_t size,size_t nmemb,FILE* curlDataPtr);

long curlChunkBgnProcInvoke (const void* transfer_info, void* curlDataPtr, int remains);
long curlChunkEndProcInvoke (void* curlDataPtr);
int curlfnmatchProcInvoke(void* curlDataPtr, const char* pattern, const char* filename);

/* Puts a ssh key into a Tcl object */
Tcl_Obj* curlsshkeyextract(Tcl_Interp* interp,const struct curl_khkey* key);

/* Function that will be invoked by libcurl to see what the user wants to
   do about the new ssh host */
size_t curlsshkeycallback(CURL* easy,                        /* easy handle */
                          const struct curl_khkey* knownkey, /* known */
                          const struct curl_khkey* foundkey, /* found */
                          enum curl_khmatch,                 /* libcurl's view on the keys */
                          void* curlData);

int curlDebugProcInvoke(CURL* curlHandle, curl_infotype infoType, char*  dataPtr, size_t size, void*  curlData);
int curlVersion (ClientData clientData, Tcl_Interp* interp,int objc,Tcl_Obj* const objv[]);
int curlEscape(ClientData clientData, Tcl_Interp* interp,int objc,Tcl_Obj* const objv[]);
int curlUnescape(ClientData clientData, Tcl_Interp* interp,int objc,Tcl_Obj* const objv[]);
int curlVersionInfo (ClientData clientData, Tcl_Interp* interp,int objc,Tcl_Obj* const objv[]);
int curlCopyCurlData (struct curlObjData* curlDataOld,struct curlObjData* curlDataNew);
int tclcurl_errorbuffer_set(struct curlObjData* data, char* name);
void tclcurl_errorbuffer_free(TclCurlErrorBuffer* error);
void tclcurl_lists_free(TclCurlLists* lists);
int tclcurl_lists_copy(struct curlObjData* data, const TclCurlLists* lists);
int tclcurl_cancel_set(struct curlObjData* data, char* name);
void tclcurl_body_set(struct curlObjData* data, char* name);
void tclcurl_file_set(TclCurlFile** slot, char* name, unsigned flags);
void tclcurl_file_free(TclCurlFile** slot);
int  curlOpenFiles (Tcl_Interp* interp,struct curlObjData* curlData);
void curlCloseFiles(struct curlObjData* curlData);

void curlSetBodyVarName(Tcl_Interp* interp,struct curlObjData* curlDataPtr);
char* curlstrdup (char* old);
void curlDetachShareHandle(struct curlObjData* curlData);

Tcl_Obj* curlCreateShareObjCmd (Tcl_Interp* interp,struct shcurlObjData*  shcurlData);
int curlShareInitObjCmd (ClientData clientData, Tcl_Interp* interp, int objc,Tcl_Obj* const objv[]);
int curlShareObjCmd (ClientData clientData, Tcl_Interp* interp, int objc,Tcl_Obj* const objv[]);
int curlCleanUpShareCmd(ClientData clientData);


int curlErrorStrings (Tcl_Interp* interp, Tcl_Obj* const objv,int type);
int curlEasyStringError (ClientData clientData, Tcl_Interp* interp,
        int objc,Tcl_Obj* const objv[]);
int curlShareStringError (ClientData clientData, Tcl_Interp* interp,
        int objc,Tcl_Obj* const objv[]);
int curlMultiStringError (ClientData clientData, Tcl_Interp* interp,
        int objc,Tcl_Obj* const objv[]);

/* */

int               TclCurl_SetOpts(Tcl_Interp* interp, struct curlObjData* curlData,Tcl_Obj* const objv,int tableIndex);
int TclCurl_SetCallbackPrefix(Tcl_Interp* interp, Tcl_Obj** slot, Tcl_Obj* value);
unsigned long int TclCurl_BuildProtocolMask(Tcl_Interp* interp, Tcl_Obj** protocols,Tcl_Size protocols_c);
long              TclCurl_FTPClearCommandChannelOpt(Tcl_Interp* interp,Tcl_Obj* opt_o);
long              TclCurl_FTPSSLMethod(Tcl_Interp* interp,Tcl_Obj* ssl_method_o);
char*             TclCurl_StripSpaces(char* str);
Tcl_Obj*          TclCurl_JoinList (Tcl_Obj** objList,Tcl_Size obj_cnt,const char* join_c);

int TclCurl_SizeT2TclSize(size_t in, Tcl_Size* out);
int TclCurl_TclSize2SizeT(Tcl_Size in, size_t* out);

#ifdef  __cplusplus
}
#endif

#endif
