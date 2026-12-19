/*
 * curl_mime.c --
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

#include "tclcurl.h"
#include "curl_mime.h"
#include "curl_setopts.h"

enum curlFormIndices {
    NAME_HTTP_OPT,
    CONTENTS_HTTP_OPT,
    FILE_HTTP_OPT,
    CONTENTTYPE_HTTP_OPT,
    CONTENTHEADER_HTTP_OPT,
    FILENAME_HTTP_OPT,
    BUFFERNAME_HTTP_OPT,
    BUFFER_HTTP_OPT,
    FILECONTENT_HTTP_OPT,
    ENCODER_HTTP_OPT
};

const static char *curlFormTable[] = {
    "name",         "contents",         "file", 
    "contenttype",  "contentheader",    "filename",
    "bufferName",   "buffer",           "filecontent", 
    "encoder", (char *)NULL
};

/*----------------------------------------------------------------------
 *
 * TclCurl_SetPostData --
 *
 *  In case there is going to be a post transfer, this function sets the
 *  data that is going to be posted.
 *
 * Parameters:
 *	interp: Tcl interpreter we are using.
 *	curlData: A pointer to the struct with the transfer data.
 *
 * Results:
 *  A standard Tcl result.
 *----------------------------------------------------------------------
 */
int
TclCurl_SetPostData(Tcl_Interp *interp,struct curlObjData *curlDataPtr) {
    Tcl_Obj *errorMsgObjPtr;

    if (curlDataPtr->postFields != NULL) {
        if (curlDataPtr->postFieldSize >= 0) {
            if (curl_easy_setopt(curlDataPtr->curl,CURLOPT_POSTFIELDSIZE_LARGE,
                                 curlDataPtr->postFieldSize)) {
                errorMsgObjPtr = Tcl_NewStringObj("Error setting POST field size",-1);
                Tcl_SetObjResult(interp,errorMsgObjPtr);
                return TCL_ERROR;
            }
        }
        if (curl_easy_setopt(curlDataPtr->curl,CURLOPT_COPYPOSTFIELDS,
                             curlDataPtr->postFields)) {
            errorMsgObjPtr = Tcl_NewStringObj("Error setting the data to post",-1);
            Tcl_SetObjResult(interp,errorMsgObjPtr);
            return TCL_ERROR;
        }
    }

    if (curlDataPtr->mime != NULL) {
        if (curl_easy_setopt(curlDataPtr->curl,CURLOPT_MIMEPOST,curlDataPtr->mime)) {
            curl_mime_free(curlDataPtr->mime);
            curlDataPtr->mime = NULL;
            errorMsgObjPtr = Tcl_NewStringObj("Error setting the data to post",-1);
            Tcl_SetObjResult(interp,errorMsgObjPtr);
            return TCL_ERROR;
        }
    }
    return TCL_OK;
}

/*----------------------------------------------------------------------
 *
 * TclCurl_ResetPostData --
 *
 *  After performing a transfer, this function is invoked to erease the
 *  posr data.
 *
 * Parameter:
 *  curlData: A pointer to the struct with the transfer data.
 *----------------------------------------------------------------------
 */

void TclCurl_ResetPostData(struct curlObjData *curlDataPtr) {
    Tcl_Free(curlDataPtr->postFields);
    curlDataPtr->postFields = NULL;
    curlDataPtr->postFieldSize = -1;
    curl_easy_setopt(curlDataPtr->curl,CURLOPT_COPYPOSTFIELDS,NULL);
    curl_easy_setopt(curlDataPtr->curl,CURLOPT_POSTFIELDSIZE_LARGE,(curl_off_t)-1);

    curl_easy_setopt(curlDataPtr->curl,CURLOPT_MIMEPOST,NULL);
    if (curlDataPtr->mime != NULL) {
        curl_mime_free(curlDataPtr->mime);
        curlDataPtr->mime = NULL;
    }
}

/*----------------------------------------------------------------------
 *
 * TclCurl_MimeAddPart --
 *
 *  Appends one MIME part described by a Tcl option/value list.
 *  The caller owns mime and must discard it on error, including any
 *  partially configured part. Header lists belong to the part only after
 *  curl_mime_headers succeeds.
 *
 * Results:
 *  A standard Tcl result, with an interpreter error message on failure.
 *----------------------------------------------------------------------
 */

static int
TclCurl_MimeAddPart(Tcl_Interp *interp, curl_mime *mime, Tcl_Obj *description)
{
    curl_mimepart*  part;
    Tcl_Size        post_data_numel;
    Tcl_Obj**       httpPostData;
    int             curlTableIndex;
    Tcl_Size        arg_p = 0;

    if (Tcl_ListObjGetElements(interp,description,&post_data_numel,&httpPostData) != TCL_OK) {
        return TCL_ERROR;
    }

    if ((post_data_numel % 2) != 0) {
        curlErrorSetOpt(interp,configTable,TCLCURLOPT_HTTPPOST,"-httppost argument must a be a list with even size");
        return TCL_ERROR;
    }

    part = curl_mime_addpart(mime);
    if (part == NULL) {
        curlErrorSetOpt(interp,configTable,TCLCURLOPT_HTTPPOST,"Could not append MIME part");
        return TCL_ERROR;
    }

    while (arg_p < post_data_numel)
    {
        /*  For consistence we assign an initial successful code
            to calls to libcurl. This code is checked before
            returning so to have a single handling of errors and
            have more streamlined code */

        CURLcode curlcode = CURLE_OK;
        if (Tcl_GetIndexFromObj(interp,httpPostData[arg_p],curlFormTable,
                                "MIME part option",TCL_EXACT,&curlTableIndex) == TCL_ERROR) {
            return TCL_ERROR;
        }

        switch (curlTableIndex) {
            case NAME_HTTP_OPT:
            {
                Tcl_Size data_l;

                curlcode = curl_mime_name(part,Tcl_GetStringFromObj(httpPostData[++arg_p],&data_l));
                break;
            }
            case CONTENTS_HTTP_OPT:
            {
                Tcl_Size    buffer_l;
                const char* tmpStr;
                size_t buffer_size;

                tmpStr = Tcl_GetStringFromObj(httpPostData[++arg_p],&buffer_l);
                if (TclCurl_TclSize2SizeT(buffer_l,&buffer_size) == 0) {
                    curlErrorSetOpt(interp,configTable,TCLCURLOPT_HTTPPOST,"Inconsistent buffer size");
                    return TCL_ERROR;
                }
                curlcode = curl_mime_data(part,tmpStr,buffer_size);

                break;
            }
            case FILE_HTTP_OPT:
            {
                Tcl_Size data_l;
                curlcode = curl_mime_filedata(part,Tcl_GetStringFromObj(httpPostData[++arg_p],&data_l));
                break;
            }
            case CONTENTTYPE_HTTP_OPT:
            {
                Tcl_Size data_l;

                curlcode = curl_mime_type(part,Tcl_GetStringFromObj(httpPostData[++arg_p],&data_l));
                break;
            }
            case CONTENTHEADER_HTTP_OPT:
            {
                struct curl_slist* curl_content_headers_l = NULL;

                if (SetoptsList(interp,&curl_content_headers_l,httpPostData[++arg_p])) {
                    curlErrorSetOpt(interp,configTable,TCLCURLOPT_HTTPPOST,"Header list invalid");
                    return TCL_ERROR;
                }

                curlcode = curl_mime_headers(part,curl_content_headers_l,1);
                if (curlcode != CURLE_OK) {
                    curl_slist_free_all(curl_content_headers_l);
                }
                break;
            }
            case BUFFERNAME_HTTP_OPT:
            case FILENAME_HTTP_OPT:
            {
                Tcl_Size data_l;
                curlcode = curl_mime_filename(part,Tcl_GetStringFromObj(httpPostData[++arg_p],&data_l));
                break;
            }
            case BUFFER_HTTP_OPT:
            {
                Tcl_Size    tcl_buffer_l;
                size_t      buffer_size;
                const char* tmpStr;

                tmpStr = (const char *) Tcl_GetByteArrayFromObj(httpPostData[++arg_p],&tcl_buffer_l);
                if (TclCurl_TclSize2SizeT(tcl_buffer_l,&buffer_size) == 0) {
                    curlErrorSetOpt(interp,configTable,TCLCURLOPT_HTTPPOST,"Inconsistent buffer size");
                    return TCL_ERROR;
                }

                curlcode = curl_mime_data(part,tmpStr,buffer_size);
                break;
            }
            case FILECONTENT_HTTP_OPT:
            {
                Tcl_Size data_l;

                curlcode = curl_mime_filedata(part,Tcl_GetStringFromObj(httpPostData[++arg_p],&data_l));
                break;
            }
            case ENCODER_HTTP_OPT:
            {
                curlcode = curl_mime_encoder(part,Tcl_GetString(httpPostData[++arg_p]));
                break;
            }
        }

        if (curlcode != CURLE_OK) { 
            curlErrorSetOpt(interp,configTable,TCLCURLOPT_HTTPPOST,curl_easy_strerror(curlcode));
            return TCL_ERROR;
        }

        arg_p++;
    }

    return TCL_OK;
}

/*----------------------------------------------------------------------
 *
 * TclCurl_HandleHttpPost --
 *
 *  Creates the top-level MIME container and appends a part. Any error
 *  discards all pending POST data.
 *----------------------------------------------------------------------
 */

int TclCurl_HandleHttpPost(TclCurlOptsArgs *coa)
{
    if (coa->curlData->mime == NULL) {
        coa->curlData->mime = curl_mime_init(coa->curlData->curl);
        if (coa->curlData->mime == NULL) {
            curlErrorSetOpt(coa->interp,configTable,coa->curlOptsIndex,"Could not initialize MIME data");
            TclCurl_ResetPostData(coa->curlData);
            return TCL_ERROR;
        }
    }

    if (TclCurl_MimeAddPart(coa->interp,coa->curlData->mime,coa->objv) != TCL_OK) {
        TclCurl_ResetPostData(coa->curlData);
        return TCL_ERROR;
    }

    return TCL_OK;
}
