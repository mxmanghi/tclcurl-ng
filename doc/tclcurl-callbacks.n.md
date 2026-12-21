---
title: tclcurl-callbacks
section: n
date: 21 December 2026
source: TclCurl 8.1.0
volume: TclCurl Callback Transfers
---

# NAME

tclcurl-callbacks - Tcl callbacks for supplying transfer and MIME body data

# SYNOPSIS

```tcl
curlHandle configure -httppost [list name field readproc commandPrefix]
{*}$commandPrefix size
{*}$commandPrefix read capacity
{*}$commandPrefix seek offset origin

curlHandle configure -readproc procedureName
curlHandle pause
curlHandle resume
```

# DESCRIPTION

TclCurl can obtain outgoing data from Tcl code instead of a fixed buffer or
file. There are two distinct interfaces:

- The **readproc** attribute inside **-httppost** supplies one MIME part's body.
  It uses a command-prefix list and the tagged protocol described below.
- The easy handle's **-readproc** option supplies upload data through the
  older, untagged interface described under **EASY READ CALLBACK**.

Neither callback directly fills a C buffer. Tcl returns the bytes, and the
binding copies them into libcurl's buffer and returns their byte count.
An ASCII `0` and a NUL byte each count as one byte, not end of input.

# MIME CALLBACK PROTOCOL

Use **'readproc'** followed by a nonempty Tcl command-prefix list as a
part's body source. TclCurl evaluates the prefix at global scope with
an operation and its arguments appended. This per-part attribute is
separate from the easy handle's **-readproc** option.

- `prefix size` is called during configuration. Return `size N`, where N
  is a nonnegative integer representable by libcurl's `curl_off_t`, or
  `unknown`. N counts source bytes before MIME transfer encoding. A zero
  length describes an empty body. Invalid results or Tcl errors fail
  configuration and discard all pending POST data. Do not reset, configure,
  perform, duplicate, or destroy the handle from this callback.
- `prefix read capacity` is called when libcurl needs input. Return one
  of the tagged messages listed below.
- `prefix seek offset origin` moves the input position. Origin is `set`,
  `cur`, or `end`; offset is a signed source-byte offset. Return `ok` after
  positioning the source, `fail` to fail the operation, or `cantseek` if
  seeking is unavailable and libcurl may try a workaround. Rewind is
  `seek 0 set`. Invalid results and Tcl errors fail seeking with a
  diagnostic. For known-length bodies, successful positions must stay
  between zero and N inclusive.

The **read** operation must return exactly one of these Tcl lists:

- `data bytes`: a nonempty byte-array payload, no longer than requested.
- `eof`: end of this part, returning zero bytes to libcurl.
- `abort`: abort the transfer with `CURLE_ABORTED_BY_CALLBACK` (42).
- `pause`: suspend reading; resume with the handle's **resume** method.

For example, `return [list data $bytes]` sends bytes, whereas `return eof`
ends the part. Neither a NUL byte nor the character `0` is an EOF marker.
Unknown tags, incorrect argument counts, empty/oversized data, and Tcl
errors abort reading. Easy **perform** reports the diagnostic; an
**-errorbuffer** also receives it. Multi transfers retain their numeric
completion code; retrieving it with multi **getinfo** publishes the
diagnostic through **-errorbuffer**.

Unknown-length bodies may use HTTP chunked transfer. For declared lengths,
early EOF or excess data aborts reading with a diagnostic. Libcurl need
not request another read after N bytes have been supplied. A known source
length does not guarantee a known encoded length (for example with
quoted-printable). Paused easy transfers require an application mechanism
to resume; the multi interface allows resuming between **perform** calls.

This operation-based protocol replaces the earlier experimental callback
invocation that passed only a capacity argument.

As with other body sources, the last source attribute wins. TclCurl owns
the retained command prefix, but the application owns any external stream
or Tcl state used by the command. No Tcl cleanup callback is invoked.
**duphandle** rejects pending callback-backed MIME bodies, including nested
ones: external stream state cannot be copied implicitly. External-state
cloning is not yet supported.

# PAUSING AND RESUMING

Returning `pause` from a MIME reader consumes no data. Retain the current
input position and return data from that same position when called again.
Once input is ready, call:

```tcl
$curlHandle resume
```

**resume** may immediately invoke the callback, so make the data available
before calling it. With the multi interface, call **resume** between calls
to the multi handle's **perform**, then continue driving transfers.
A synchronous easy **perform** does not return merely because input paused;
it requires another application mechanism to arrange resumption. A Tcl timer
alone does not ensure the event loop runs during synchronous **perform**.

# LIFETIME AND ERRORS

Size discovery invokes Tcl during configuration; reads and seeks invoke Tcl
while libcurl is processing the transfer. Keep command prefixes, channels,
and application state usable for the required lifetime. Avoid destructive
handle operations from callbacks. A callback error must not be used as an
EOF indication: it fails configuration or aborts the transfer.

The binding releases its retained prefix when a part is replaced or its MIME
tree is discarded. The application must close its channels and release its
own state. Reset, transfer completion, and cleanup do not invoke a Tcl
resource-cleanup callback.

For declared lengths, provide exactly the stated number of source bytes.
Do not confuse a part's length with the complete multipart request length,
which includes headers and boundaries. Data must remain reproducible when
redirects or authentication require a rewind. A nonseekable producer can
return `cantseek`; this does not guarantee that replay will succeed.

# EXAMPLE: A SEEKABLE FILE SOURCE

This command prefix uses a binary Tcl channel. Its size operation obtains
the full length without changing the current position; its seek operation
maps the protocol origins to Tcl's channel origins.

```tcl
proc mimeFileSource {channel operation args} {
    switch -- $operation {
        size {
            set position [tell $channel]
            seek $channel 0 end
            set length [tell $channel]
            seek $channel $position start
            return [list size $length]
        }
        read {
            lassign $args capacity
            set bytes [read $channel $capacity]
            if {[string length $bytes] == 0} {
                return eof
            }
            return [list data $bytes]
        }
        seek {
            lassign $args offset origin
            set origins [dict create set start cur current end end]
            if {[catch {seek $channel $offset [dict get $origins $origin]}]} {
                return fail
            }
            return ok
        }
        default {error "unknown MIME operation: $operation"}
    }
}

proc uploadWithCallback {url path} {
    set channel [open $path rb]
    set handle [curl::init]
    try {
        $handle configure -url $url -bodyvar response \
            -httppost [list name attachment filename [file tail $path] \
                readproc [list mimeFileSource $channel]]
        $handle perform
        return $response
    } finally {
        $handle cleanup
        close $channel
    }
}
```

This example assumes a seekable file whose contents remain stable throughout
the transfer. For nonblocking channels, an empty read need not mean EOF;
check channel state and arrange pause/resume instead.

# EASY READ CALLBACK

The easy handle's **-readproc** option predates the MIME protocol. TclCurl
calls the named procedure with one argument: the maximum number of bytes
requested. Return the bytes themselves, not their length or a tagged list.
Return an empty byte sequence to indicate EOF; a Tcl error aborts reading.

```tcl
proc uploadReader {capacity} {
    global uploadChannel
    return [read $uploadChannel $capacity]
}
```

Do not return the integer `0` to signal EOF: it supplies the character `0`.
Never return more bytes than requested. If an upload length was configured,
ending input early may leave the server waiting for missing bytes. TFTP
uploads require full requested blocks except for the final block.

The easy **-readproc** interface does not use the MIME `size`, `read`, or
`seek` operations and does not interpret `{pause}` or `{abort}` as control
messages. See **TclCurl(n)** for upload configuration and the other callback
options, including **-writeproc**, **-progressproc**, and **-command**.

# SEE ALSO

TclCurl(n), tclcurl_multi(n), curl_mime_data_cb(3), curl_easy_pause(3)
