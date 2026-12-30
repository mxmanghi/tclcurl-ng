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

#include <limits.h>
#include <stdint.h>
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
    READPROC_HTTP_OPT,
    MIME_OPTION_COUNT
};

const static char* curlFormTable[] = {
    "name",         "contents",         "file", 
    "contenttype",  "contentheader",    "filename",
    "bufferName",   "buffer",           "filecontent", 
    "encoder", "subparts", "readproc", (char *)NULL
};

/* Each part owns a retained command prefix. No Tcl code runs from freefunc:
 * replacement, reset and deferred handle destruction may all release it. */
typedef struct {
    struct curlObjData *owner;
    Tcl_Obj *prefix;
    Tcl_Obj *statusKey, *dataKey;
    curl_off_t length;
    curl_off_t position;
} TclCurlMimeReader;

static void
TclCurl_MimeReaderFree(void *arg)
{
    TclCurlMimeReader *reader = arg;
    Tcl_DecrRefCount(reader->prefix);
    Tcl_DecrRefCount(reader->statusKey);
    Tcl_DecrRefCount(reader->dataKey);
    Tcl_Free((char *)reader);
}

/* Keep callback failures until transfer dispatch can report them. */
static void
TclCurl_MimeSaveError(TclCurlMimeReader *reader)
{
    Tcl_Interp *interp = reader->owner->interp;
    if (!Tcl_GetStringResult(interp)[0])
        Tcl_SetObjResult(interp,Tcl_NewStringObj("MIME callback failed without a diagnostic",-1));
    if (!reader->owner->postData->readError) {
        reader->owner->postData->readError = Tcl_DuplicateObj(Tcl_GetObjResult(interp));
        Tcl_IncrRefCount(reader->owner->postData->readError);
    }
}

/* Adapt MimeReader instances once. Ordinary command prefixes and users
 * loading only the shared library retain the direct callback protocol. */
static int
TclCurl_MimeAdaptPrefix(TclCurlMimeReader *reader)
{
    Tcl_Interp *interp = reader->owner->interp;
    const char *adapter = "::curl::mimeReaderPrefix";
    Tcl_Obj *objv[2], *prefix;
    int code;

    if (!Tcl_FindCommand(interp,adapter,NULL,TCL_GLOBAL_ONLY)) return TCL_OK;
    objv[0] = Tcl_NewStringObj(adapter,-1);
    objv[1] = reader->prefix;
    Tcl_IncrRefCount(objv[0]);
    code = Tcl_EvalObjv(interp,2,objv,TCL_EVAL_GLOBAL);
    Tcl_DecrRefCount(objv[0]);
    if (code != TCL_OK) return TCL_ERROR;
    prefix = Tcl_GetObjResult(interp);
    Tcl_IncrRefCount(prefix);
    Tcl_DecrRefCount(reader->prefix);
    reader->prefix = prefix;
    Tcl_ResetResult(interp);
    return TCL_OK;
}

static int
TclCurl_MimeSize(TclCurlMimeReader *reader)
{
    Tcl_Interp *interp = reader->owner->interp;
    Tcl_Obj *command = Tcl_DuplicateObj(reader->prefix), **items;
    Tcl_Size count;
    Tcl_WideInt length;
    int code;
    Tcl_IncrRefCount(command);
    Tcl_ListObjAppendElement(interp,command,Tcl_NewStringObj("size",-1));
    code = Tcl_EvalObjEx(interp,command,TCL_EVAL_GLOBAL);
    Tcl_DecrRefCount(command);
    if (code != TCL_OK) return TCL_ERROR;
    if (Tcl_ListObjGetElements(interp,Tcl_GetObjResult(interp),&count,&items) != TCL_OK)
        return TCL_ERROR;
    if (count == 1 && !strcmp(Tcl_GetString(items[0]),"unknown") &&
        Tcl_GetCharLength(items[0]) == 7) {
        reader->length = -1;
    } else if (count == 2 && !strcmp(Tcl_GetString(items[0]),"size") &&
               Tcl_GetCharLength(items[0]) == 4) {
        if (Tcl_GetWideIntFromObj(interp,items[1],&length) != TCL_OK) return TCL_ERROR;
        if (length < 0 || (Tcl_WideInt)(curl_off_t)length != length) goto invalid;
        reader->length = (curl_off_t)length;
    } else {
invalid:
        Tcl_SetObjResult(interp,Tcl_NewStringObj(
            "MIME size callback must return {size nonnegativeInteger} or {unknown}",-1));
        return TCL_ERROR;
    }
    Tcl_ResetResult(interp);
    return TCL_OK;
}

static int
TclCurl_MimeSeek(void *arg, curl_off_t offset, int origin)
{
    TclCurlMimeReader *reader = arg;
    Tcl_Interp *interp = reader->owner->interp;
    Tcl_Obj *command;
    Tcl_Obj **items;
    Tcl_Size count;
    const char *name = origin == SEEK_SET ? "set" : origin == SEEK_CUR ? "cur" :
                       origin == SEEK_END ? "end" : NULL;
    int answer;
    if (!name) return CURL_SEEKFUNC_FAIL;
    command = Tcl_DuplicateObj(reader->prefix);
    Tcl_IncrRefCount(command);
    Tcl_ListObjAppendElement(interp,command,Tcl_NewStringObj("seek",-1));
    Tcl_ListObjAppendElement(interp,command,Tcl_NewWideIntObj((Tcl_WideInt)offset));
    Tcl_ListObjAppendElement(interp,command,Tcl_NewStringObj(name,-1));
    answer = Tcl_EvalObjEx(interp,command,TCL_EVAL_GLOBAL);
    Tcl_DecrRefCount(command);
    if (answer != TCL_OK) goto error;
    if (Tcl_ListObjGetElements(interp,Tcl_GetObjResult(interp),&count,&items) != TCL_OK)
        goto error;
    if (count == 1 && !strcmp(Tcl_GetString(items[0]),"ok") && Tcl_GetCharLength(items[0]) == 2) {
        /* Track position only for known-length sources. Reject out-of-range
         * positions without signed overflow before updating accounting. */
        if (reader->length >= 0) {
            curl_off_t base = origin == SEEK_SET ? 0 : origin == SEEK_CUR ?
                              reader->position : reader->length;
            if (offset < -base || offset > reader->length - base) {
                Tcl_SetObjResult(interp,Tcl_NewStringObj("MIME seek position exceeds declared body bounds",-1));
                goto error;
            }
            reader->position = base + offset;
        }
        answer = CURL_SEEKFUNC_OK;
    } else if (count == 1 && !strcmp(Tcl_GetString(items[0]),"fail") && Tcl_GetCharLength(items[0]) == 4) {
        answer = CURL_SEEKFUNC_FAIL;
    } else if (count == 1 && !strcmp(Tcl_GetString(items[0]),"cantseek") && Tcl_GetCharLength(items[0]) == 8) {
        answer = CURL_SEEKFUNC_CANTSEEK;
    } else {
        Tcl_SetObjResult(interp,Tcl_NewStringObj("MIME seek callback must return {ok}, {fail}, or {cantseek}",-1));
        goto error;
    }
    Tcl_ResetResult(interp);
    return answer;
error:
    TclCurl_MimeSaveError(reader);
    return CURL_SEEKFUNC_FAIL;
}

static size_t
TclCurl_MimeRead(char *buffer, size_t size, size_t count, void *arg)
{
    TclCurlMimeReader *reader = arg;
    Tcl_Interp *interp = reader->owner->interp;
    Tcl_Obj *command, *result, *statusObj, *payload;
    Tcl_Size keyCount, bytesLength, statusLength;
    size_t capacity, bytes;
    unsigned char *data;
    const char *status;
    size_t answer = CURL_READFUNC_ABORT;

    if (size && count > (size_t)-1 / size) return CURL_READFUNC_ABORT;
    capacity = size * count;
    if (!capacity) return 0;
    /* The requested amount must fit Tcl's byte-array length type. */
#if TCL_MAJOR_VERSION < 9
    if (capacity > INT_MAX) capacity = INT_MAX;
#else
    if (capacity > PTRDIFF_MAX) capacity = PTRDIFF_MAX;
#endif
    command = Tcl_DuplicateObj(reader->prefix);
    Tcl_IncrRefCount(command);
    Tcl_ListObjAppendElement(interp,command,Tcl_NewStringObj("read",-1));
    Tcl_ListObjAppendElement(interp,command,Tcl_NewWideIntObj((Tcl_WideInt)capacity));
    if (Tcl_EvalObjEx(interp,command,TCL_EVAL_GLOBAL) != TCL_OK) {
        Tcl_DecrRefCount(command);
        goto error;
    }
    Tcl_DecrRefCount(command);
    result = Tcl_GetObjResult(interp);
    if (Tcl_DictObjSize(interp,result,&keyCount) != TCL_OK) goto error;
    if (keyCount != 2) goto malformed;
    if (Tcl_DictObjGet(interp,result,reader->statusKey,&statusObj) != TCL_OK ||
        Tcl_DictObjGet(interp,result,reader->dataKey,&payload) != TCL_OK) goto error;
    if (!statusObj || !payload) goto malformed;

    status = Tcl_GetStringFromObj(statusObj,&statusLength);
    if ((size_t)statusLength != strlen(status)) goto malformed;
    if (!strcmp(status,"ok")) {
        data = Tcl_GetByteArrayFromObj(payload,&bytesLength);
        if (!TclCurl_TclSize2SizeT(bytesLength,&bytes) || !bytes || bytes > capacity) {
            Tcl_SetObjResult(interp,Tcl_NewStringObj(
                "MIME readproc data must contain 1 to the requested number of bytes",-1));
            goto error;
        }
        if (reader->length >= 0 && (Tcl_WideInt)bytes > reader->length - reader->position) {
            Tcl_SetObjResult(interp,Tcl_NewStringObj("MIME read callback exceeded declared body length",-1));
            goto error;
        }
        if (reader->length >= 0) reader->position += (curl_off_t)bytes;
        memcpy(buffer,data,bytes);
        answer = bytes;
    } else if (Tcl_GetCharLength(payload) != 0) {
        Tcl_SetObjResult(interp,Tcl_NewStringObj(
            "MIME readproc data must be empty unless status is ok",-1));
        goto error;
    } else if (!strcmp(status,"eof")) {
        if (reader->length >= 0 && reader->position != reader->length) {
            Tcl_SetObjResult(interp,Tcl_NewStringObj("MIME read callback reached EOF before declared body length",-1));
            goto error;
        }
        answer = 0;
    } else if (!strcmp(status,"pause")) {
        answer = CURL_READFUNC_PAUSE;
    } else if (!strcmp(status,"abort")) {
        answer = CURL_READFUNC_ABORT;
    } else {
        Tcl_SetObjResult(interp,Tcl_NewStringObj(
            "MIME readproc status must be ok, eof, pause, or abort",-1));
        goto error;
    }
    Tcl_ResetResult(interp);
    return answer;

malformed:
    Tcl_SetObjResult(interp,Tcl_NewStringObj(
        "MIME readproc must return a dictionary with exactly the keys status and data",-1));
error:
    TclCurl_MimeSaveError(reader);
    return CURL_READFUNC_ABORT;
}

/* Called after libcurl returns, so its generic abort text cannot overwrite
 * the more useful Tcl diagnostic. Multi clients retain numeric CURLcodes. */
void
TclCurl_MimeReportError(struct curlObjData *data)
{
    if (data->postData && data->postData->readError && data->errorBuffer) {
        snprintf(data->errorBuffer->buffer,CURL_ERROR_SIZE,"%s",
                 Tcl_GetString(data->postData->readError));
    }
}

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
    if (post->readError) Tcl_DecrRefCount(post->readError);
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
TclCurl_MimeAddPart(Tcl_Interp* interp, struct curlObjData* owner, curl_mime* mime,
                    Tcl_Obj* description, unsigned int depth, Tcl_Obj** snapshotPtr)
{
    CURL *easy = owner->curl;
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
                    if (TclCurl_MimeAddPart(interp,owner,children,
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
            case READPROC_HTTP_OPT:
            {
                Tcl_Size count;
                TclCurlMimeReader *reader;
                Tcl_Obj *prefix = httpPostData[++arg_p];
                TclCurlHandleState savedState = owner->state;
                int code;
                if (Tcl_ListObjLength(interp,prefix,&count) != TCL_OK) goto error;
                if (!count) {
                    Tcl_SetObjResult(interp,Tcl_NewStringObj("MIME readproc command prefix must not be empty",-1));
                    goto error;
                }
                reader = (TclCurlMimeReader *)Tcl_Alloc(sizeof(*reader));
                reader->owner = owner;
                reader->prefix = Tcl_DuplicateObj(prefix);
                Tcl_IncrRefCount(reader->prefix);
                /* Reuse the dictionary keys for every read of this part. */
                reader->statusKey = Tcl_NewStringObj("status",-1);
                reader->dataKey = Tcl_NewStringObj("data",-1);
                Tcl_IncrRefCount(reader->statusKey);
                Tcl_IncrRefCount(reader->dataKey);
                reader->position = 0;
                /* Both steps can run Tcl code before MIMEPOST is attached.
                 * Guard against reset/configure/cleanup reentry. */
                owner->state = TCLCURL_PREPARING;
                code = count == 1 ? TclCurl_MimeAdaptPrefix(reader) : TCL_OK;
                if (code == TCL_OK) code = TclCurl_MimeSize(reader);
                owner->state = savedState;
                if (code != TCL_OK) {
                    TclCurl_MimeReaderFree(reader);
                    goto error;
                }
                curlcode = curl_mime_data_cb(part,reader->length,TclCurl_MimeRead,
                                             TclCurl_MimeSeek,TclCurl_MimeReaderFree,reader);
                if (curlcode != CURLE_OK) TclCurl_MimeReaderFree(reader);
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
            savedIndex == SUBPARTS_HTTP_OPT || savedIndex == READPROC_HTTP_OPT) {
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

    if (TclCurl_MimeAddPart(coa->interp,coa->curlData,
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

/* Descriptions are validated canonical lists, including nested children. */
static int
TclCurl_MimeHasReader(Tcl_Obj *parts)
{
    Tcl_Size count, i, length, j;
    Tcl_Obj **descriptions, **fields;
    Tcl_ListObjGetElements(NULL,parts,&count,&descriptions);
    for (i = 0; i < count; i++) {
        Tcl_ListObjGetElements(NULL,descriptions[i],&length,&fields);
        for (j = 0; j < length; j += 2) {
            const char *key = Tcl_GetString(fields[j]);
            if (!strcmp(key,"readproc")) return 1;
            if (!strcmp(key,"subparts") && TclCurl_MimeHasReader(fields[j+1])) return 1;
        }
    }
    return 0;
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
    if (post->mimeDescriptions && TclCurl_MimeHasReader(post->mimeDescriptions)) {
        Tcl_SetObjResult(interp,Tcl_NewStringObj("Cannot duplicate pending callback-backed MIME data",-1));
        return TCL_ERROR;
    }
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
        if (TclCurl_MimeAddPart(interp,destination,copy->mime,
                              parts[i],0,&snapshot) != TCL_OK)
            return TCL_ERROR;
        Tcl_ListObjAppendElement(interp,copy->mimeDescriptions,snapshot);
    }
    return TCL_OK;
}
