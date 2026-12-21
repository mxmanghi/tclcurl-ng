/*
 * curl_mime.h --
 *
 * mime formatted multipart form data management. 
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
 */

#ifndef __curl_mime_h__
#define __curl_mime_h__

typedef struct TclCurlOptionDef TclCurlOptionDef;
typedef struct TclCurlOptsArgs TclCurlOptsArgs;

struct TclCurlPostData {
    char*       fields;
    curl_off_t  fieldSize;
    curl_mime*  mime;
    Tcl_Obj*    mimeDescriptions;
    Tcl_Obj*    readError;
};

TclCurlPostData* tclcurl_post_get(struct curlObjData* data);
int     TclCurl_SetPostData(Tcl_Interp* interp,struct curlObjData* curlDataPtr);
void    TclCurl_MimeReportError(struct curlObjData* data);
void    TclCurl_FreePostData(struct curlObjData* curlDataPtr);
void    TclCurl_ResetPostData(struct curlObjData* curlDataPtr);
int     TclCurl_CopyPostData(Tcl_Interp* interp, struct curlObjData* source,
                         struct curlObjData* destination);
/* Internal helper used by the setopts handler table. */
int     TclCurl_HandleHttpPost(TclCurlOptsArgs* args);

#endif
