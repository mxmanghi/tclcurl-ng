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
    ENCODER_HTTP_OPT,
    SUBPARTS_HTTP_OPT,
    MIME_OPTION_COUNT
};

const static char* curlFormTable[] = {
    "name",         "contents",         "file", 
    "contenttype",  "contentheader",    "filename",
    "bufferName",   "buffer",           "filecontent", 
    "encoder", "subparts", (char *)NULL
};

TclCurlPostData*
tclcurl_post_get(struct curlObjData* data)
{
    if (!data->postData) {
        data->postData = (TclCurlPostData *)Tcl_Alloc(sizeof(*data->postData));
        memset(data->postData, 0, sizeof(*data->postData));
        data->postData->fieldSize = -1;
    }
    return data->postData;
}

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
TclCurl_SetPostData(Tcl_Interp* interp,struct curlObjData* curlDataPtr) {
    Tcl_Obj* errorMsgObjPtr;
    TclCurlPostData* post = curlDataPtr->postData;

    if (!post) return TCL_OK;

    if (post->fields != NULL) {
        if (post->fieldSize >= 0) {
            if (curl_easy_setopt(curlDataPtr->curl,CURLOPT_POSTFIELDSIZE_LARGE,
                                 post->fieldSize)) {
                errorMsgObjPtr = Tcl_NewStringObj("Error setting POST field size",-1);
                Tcl_SetObjResult(interp,errorMsgObjPtr);
                return TCL_ERROR;
            }
        }
        if (curl_easy_setopt(curlDataPtr->curl,CURLOPT_COPYPOSTFIELDS,
                             post->fields)) {
            errorMsgObjPtr = Tcl_NewStringObj("Error setting the data to post",-1);
            Tcl_SetObjResult(interp,errorMsgObjPtr);
            return TCL_ERROR;
        }
    }

    if (post->mime != NULL) {
        if (curl_easy_setopt(curlDataPtr->curl,CURLOPT_MIMEPOST,post->mime)) {
            curl_mime_free(post->mime);
            post->mime = NULL;
            errorMsgObjPtr = Tcl_NewStringObj("Error setting the data to post",-1);
            Tcl_SetObjResult(interp,errorMsgObjPtr);
            return TCL_ERROR;
        }
    }
    return TCL_OK;
}

/*----------------------------------------------------------------------
 *
 * TclCurl_FreePostData --
 *
 *  Releases owned POST storage without accessing the easy handle. The
 *  caller must ensure libcurl will no longer use this storage. Clearing
 *  the fields makes repeated calls safe, including after easy cleanup.
 *
 * Parameter:
 *  curlDataPtr: A pointer to the struct with the transfer data.
 *----------------------------------------------------------------------
 */

void TclCurl_FreePostData(struct curlObjData* curlDataPtr) {
    TclCurlPostData* post = curlDataPtr->postData;

    if (!post) return;
    if (post->mimeDescriptions) Tcl_DecrRefCount(post->mimeDescriptions);
    Tcl_Free(post->fields);
    curl_mime_free(post->mime);
    Tcl_Free((char *)post);
    curlDataPtr->postData = NULL;
}

/*----------------------------------------------------------------------
 *
 * TclCurl_ResetPostData --
 *
 *  Detaches POST data from a live, inactive easy handle, then releases
 *  the owned storage.
 *----------------------------------------------------------------------
 */

void TclCurl_ResetPostData(struct curlObjData* curlDataPtr) {
    if (!curlDataPtr->postData) return;
    curl_easy_setopt(curlDataPtr->curl,CURLOPT_COPYPOSTFIELDS,NULL);
    curl_easy_setopt(curlDataPtr->curl,CURLOPT_POSTFIELDSIZE_LARGE,(curl_off_t)-1);
    curl_easy_setopt(curlDataPtr->curl,CURLOPT_MIMEPOST,NULL);
    TclCurl_FreePostData(curlDataPtr);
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

#define TCLCURL_MIME_MAX_DEPTH 64

static int
TclCurl_MimeAddPart(Tcl_Interp* interp, CURL* easy, curl_mime* mime,
                    Tcl_Obj* description, unsigned int depth, Tcl_Obj** snapshotPtr)
{
    curl_mimepart*  part;
    Tcl_Size        post_data_numel;
    Tcl_Obj**       httpPostData;
    int             curlTableIndex;
    Tcl_Size        arg_p = 0;
    Tcl_Obj* settings[MIME_OPTION_COUNT] = {NULL};
    Tcl_Obj* value = NULL;
    Tcl_Obj* snapshot;
    int bodyIndex = -1;
    int savedIndex;
    int i;

    *snapshotPtr = NULL;

    if (depth > TCLCURL_MIME_MAX_DEPTH) {
        curlErrorSetOpt(interp,configTable,TCLCURLOPT_HTTPPOST,
                       "MIME nesting exceeds 64 subparts levels");
        goto error;
    }

    if (Tcl_ListObjGetElements(interp,description,&post_data_numel,&httpPostData) != TCL_OK) {
        goto error;
    }

    if ((post_data_numel % 2) != 0) {
        curlErrorSetOpt(interp,configTable,TCLCURLOPT_HTTPPOST,"-httppost argument must a be a list with even size");
        goto error;
    }

    part = curl_mime_addpart(mime);
    if (part == NULL) {
        curlErrorSetOpt(interp,configTable,TCLCURLOPT_HTTPPOST,"Could not append MIME part");
        goto error;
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
            goto error;
        }

        savedIndex = curlTableIndex;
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
                    goto error;
                }
                curlcode = curl_mime_data(part,tmpStr,buffer_size);
                value = Tcl_NewByteArrayObj((const unsigned char *)tmpStr,buffer_l);
                savedIndex = BUFFER_HTTP_OPT;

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
                    goto error;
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
                    goto error;
                }

                curlcode = curl_mime_data(part,tmpStr,buffer_size);
                value = Tcl_NewByteArrayObj((const unsigned char *)tmpStr,tcl_buffer_l);
                break;
            }
            case FILECONTENT_HTTP_OPT:
            {
                Tcl_Size data_l;

                curlcode = curl_mime_filedata(part,Tcl_GetStringFromObj(httpPostData[++arg_p],&data_l));
                break;
            }
            case SUBPARTS_HTTP_OPT:
            {
                Tcl_Size count;
                Tcl_Size i;
                Tcl_Obj** descriptions;
                curl_mime* children;

                if (Tcl_ListObjGetElements(interp,httpPostData[++arg_p],
                                          &count,&descriptions) != TCL_OK) {
                    goto error;
                }

                /* Initialize a new empty MIME contaier to be nested into the current part */

                children = curl_mime_init(easy);
                if (children == NULL) {
                    curlErrorSetOpt(interp,configTable,TCLCURLOPT_HTTPPOST,
                                   "Could not initialize MIME data");
                    goto error;
                }
                value = Tcl_NewListObj(0,NULL);
                for (i = 0; i < count; i++) {
                    Tcl_Obj* child;
                    if (TclCurl_MimeAddPart(interp,easy,children,
                                           descriptions[i],depth + 1,&child) != TCL_OK) {
                        curl_mime_free(children);
                        goto error;
                    }
                    Tcl_ListObjAppendElement(interp,value,child);
                }
                curlcode = curl_mime_subparts(part,children);

                /* Ownership transfers to part only on success. */

                if (curlcode != CURLE_OK) {
                    curl_mime_free(children);
                }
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
            goto error;
        }

        /* Save only effective settings, not superseded data sources. Freeze
         * memory bodies as bytes so later Tcl shimmering cannot change them. */
        if (savedIndex == BUFFERNAME_HTTP_OPT) savedIndex = FILENAME_HTTP_OPT;
        if (savedIndex == FILECONTENT_HTTP_OPT) savedIndex = FILE_HTTP_OPT;
        if (value == NULL) {
            Tcl_Size length;
            const char* text = Tcl_GetStringFromObj(httpPostData[arg_p],&length);
            value = Tcl_NewStringObj(text,length);
        }
        if (savedIndex == FILE_HTTP_OPT) {
            const char* path = Tcl_GetString(value);
            const char* base = strrchr(path,'/');
#ifdef _WIN32
            const char* backslash = strrchr(path,'\\');
            if (backslash != NULL && (base == NULL || backslash > base)) base = backslash;
#endif
            /* curl_mime_filedata also replaces the advertised filename. */
            if (settings[FILENAME_HTTP_OPT] != NULL)
                Tcl_DecrRefCount(settings[FILENAME_HTTP_OPT]);
            settings[FILENAME_HTTP_OPT] = Tcl_NewStringObj(base ? base + 1 : path,-1);
            Tcl_IncrRefCount(settings[FILENAME_HTTP_OPT]);
        }
        if (savedIndex == BUFFER_HTTP_OPT || savedIndex == FILE_HTTP_OPT ||
            savedIndex == SUBPARTS_HTTP_OPT) {
            if (bodyIndex >= 0) {
                Tcl_DecrRefCount(settings[bodyIndex]);
                settings[bodyIndex] = NULL;
            }
            bodyIndex = savedIndex;
        }
        if (settings[savedIndex] != NULL) Tcl_DecrRefCount(settings[savedIndex]);
        settings[savedIndex] = value;
        Tcl_IncrRefCount(value);
        value = NULL;
        arg_p++;
    }

    snapshot = Tcl_NewListObj(0,NULL);
    /* Apply the body first: filedata has a filename side effect, which the
     * saved explicit filename below must override. */
    if (bodyIndex >= 0) {
        Tcl_ListObjAppendElement(interp,snapshot,Tcl_NewStringObj(curlFormTable[bodyIndex],-1));
        Tcl_ListObjAppendElement(interp,snapshot,settings[bodyIndex]);
    }
    for (i = 0; i < MIME_OPTION_COUNT; i++) {
        if (settings[i] != NULL) {
            if (i != bodyIndex) {
                Tcl_ListObjAppendElement(interp,snapshot,Tcl_NewStringObj(curlFormTable[i],-1));
                Tcl_ListObjAppendElement(interp,snapshot,settings[i]);
            }
            Tcl_DecrRefCount(settings[i]);
        }
    }
    *snapshotPtr = snapshot;
    return TCL_OK;

error:
    if (value != NULL) {
        Tcl_IncrRefCount(value);
        Tcl_DecrRefCount(value);
    }
    for (i = 0; i < MIME_OPTION_COUNT; i++) {
        if (settings[i] != NULL) Tcl_DecrRefCount(settings[i]);
    }
    return TCL_ERROR;
}

/*----------------------------------------------------------------------
 *
 * TclCurl_HandleHttpPost --
 *
 *  Creates the top-level MIME container and appends a part. Any error
 *  discards all pending POST data.
 *----------------------------------------------------------------------
 */

int TclCurl_HandleHttpPost(TclCurlOptsArgs* coa)
{
    Tcl_Obj* snapshot;
    TclCurlPostData* post = tclcurl_post_get(coa->curlData);
    if (post->mime == NULL) {
        post->mime = curl_mime_init(coa->curlData->curl);
        if (post->mime == NULL) {
            curlErrorSetOpt(coa->interp,configTable,coa->curlOptsIndex,"Could not initialize MIME data");
            TclCurl_ResetPostData(coa->curlData);
            return TCL_ERROR;
        }
    }

    if (TclCurl_MimeAddPart(coa->interp,coa->curlData->curl,
                            post->mime,coa->objv,0,&snapshot) != TCL_OK) {
        TclCurl_ResetPostData(coa->curlData);
        return TCL_ERROR;
    }

    if (post->mimeDescriptions == NULL) {
        post->mimeDescriptions = Tcl_NewListObj(0,NULL);
        Tcl_IncrRefCount(post->mimeDescriptions);
    }
    Tcl_ListObjAppendElement(coa->interp,post->mimeDescriptions,snapshot);

    return TCL_OK;
}

/* Rebuild an independently owned tree from the saved effective descriptions.
 * The destination is unpublished and its caller frees it on failure. */
int
TclCurl_CopyPostData(Tcl_Interp* interp, struct curlObjData* source,
                 struct curlObjData* destination)
{
    Tcl_Size count;
    Tcl_Size i;
    Tcl_Obj** parts;
    TclCurlPostData* copy;
    const TclCurlPostData* post = source->postData;

    if (!post) return TCL_OK;
    copy = tclcurl_post_get(destination);
    copy->fields = curlstrdup(post->fields);
    copy->fieldSize = post->fieldSize;
    if (!post->mime) return TCL_OK;
    if (Tcl_ListObjGetElements(interp,post->mimeDescriptions,&count,&parts) != TCL_OK)
        return TCL_ERROR;
    copy->mime = curl_mime_init(destination->curl);
    if (copy->mime == NULL) {
        Tcl_SetObjResult(interp,Tcl_NewStringObj("Could not initialize duplicate MIME data",-1));
        return TCL_ERROR;
    }
    copy->mimeDescriptions = Tcl_NewListObj(0,NULL);
    Tcl_IncrRefCount(copy->mimeDescriptions);
    for (i = 0; i < count; i++) {
        Tcl_Obj* snapshot;
        if (TclCurl_MimeAddPart(interp,destination->curl,copy->mime,
                              parts[i],0,&snapshot) != TCL_OK)
            return TCL_ERROR;
        Tcl_ListObjAppendElement(interp,copy->mimeDescriptions,snapshot);
    }
    return TCL_OK;
}
