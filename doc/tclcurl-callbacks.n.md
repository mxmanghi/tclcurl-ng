---
title: tclcurl-callbacks
section: n
date: 30 December 2026
source: TclCurl 8.1.0
volume: TclCurl Callback Transfers
---

# NAME

tclcurl-callbacks - Tcl callbacks for supplying transfer and MIME body data

# INTRODUCTION

The MIME **readproc** interface lets a Tcl application supply data on
demand for an individual part of a multipart message. The application
can start uploading a CSV report, a PDF file, or another data set while
it is still generating the content and the final size is unknown.

The application registers a Tcl command called a **reader** with the
part's `readproc` attribute. TclCurl calls the reader to ask for the
length, request the next bytes or reposition the source. The reader
supplies only the body bytes of its part. Libcurl assembles the message
and supplies the MIME headers and boundaries.

**Loading the TclOO reader class**

TclCurl 8.1 includes the abstract TclOO class `::curl::MimeReader`. Run
`package require TclCurl 8.1` before defining a subclass. The installed
`pkgIndex.tcl` loads the shared library and sources `tclcurl.tcl`, which
defines the class.

To try an in-tree build before installation, start a fresh Tcl shell in
the project root. Add that directory to Tcl's package search path so the
generated `pkgIndex.tcl` can load the library and `generic/tclcurl.tcl`.

```tcl
lappend auto_path [pwd]
package require TclCurl 8.1
```

If you load the shared library directly with `load`, follow it with
`source generic/tclcurl.tcl` from the project root to define the class.

**Start with one method**

Subclass `::curl::MimeReader` and implement `readBytes {num_bytes}`. Return
up to `num_bytes` bytes per call. Return an empty string at end of input
and raise a Tcl error if the source fails. The base class handles the
callback protocol. A blocking binary channel needs only the following code.

```tcl
package require TclCurl 8.1

oo::class create ChannelReader {
    superclass ::curl::MimeReader
    variable channel

    constructor {ch} {set channel $ch}

    method readBytes {num_bytes} {
        return [chan read $channel $num_bytes]
    }
}
```

The application passes the object command as the part's `readproc`.
This example assumes that `channel` is an open blocking binary channel
and `url` accepts multipart POSTs.

```tcl
set reader [ChannelReader new $channel]
set handle [curl::init]
try {
    $handle configure -url $url         \
                      -bodyvar response \
                      -httppost [list name attachment readproc [list $reader]]
    $handle perform
} finally {
    $handle cleanup
    $reader destroy
}
```

The caller still owns the channel. The reader keeps its state in the
object. A source that knows its length or can rewind can also implement
`sourceSize` or `seekSource`. See **MIMEREADER METHODS** for these options.

**Independent data sources for each part**

Each occurrence of **-httppost** adds a part with its own data source
to the same message. A part can take text from `contents`, binary data
from `buffer`, file data from `file` or `filecontent`, or bytes from a
`readproc` callback. A part can also contain `subparts`, each with its
own source.

For example, given two readers and a path to a file, one request can
combine a title, a file and two independent streams.

```tcl
$handle configure \
    -httppost [list name title contents "Monthly inventory"] \
    -httppost [list name notes file $notesPath] \
    -httppost [list name current readproc [list $currentReader]] \
    -httppost [list name previous readproc [list $previousReader]]
```

Each reader reports its own length and end of input. The two readers
can be instances of the same class with separate channels. Pausing one
reader suspends the entire upload. Aborting it ends the transfer.

The easy handle's **-readproc** option uses a separate interface. Its
procedure receives only the maximum number of bytes to return.
See **EASY READ CALLBACK**.

# SYNOPSIS

**1. The application registers a reader for one MIME part**

For a TclOO reader, pass the object name as a one-element command prefix.

```tcl
$handle configure -httppost [list name field readproc [list $reader]]
```

A procedure or other Tcl command can implement the full protocol
directly. Its command prefix can include fixed arguments.

```tcl
set commandPrefix [list inventoryReader ::report]
$handle configure -httppost [list name report readproc $commandPrefix]
```

**2. TclCurl invokes the reader**

TclCurl appends the operation and its arguments to the registered prefix.
It asks for the size during configuration and requests bytes or a change
of position during the transfer. The argument `num_bytes` gives the byte
limit for one read.

```tcl
{*}$commandPrefix size
{*}$commandPrefix read $num_bytes
{*}$commandPrefix seek $offset $origin
```

When the prefix is `[list $reader]`, TclCurl calls the object's methods
directly. Any TclOO object can implement **MIME CALLBACK PROTOCOL**,
regardless of its superclass.

```tcl
$reader size
$reader read $num_bytes
$reader seek $offset $origin
```

**Transfer control**

```tcl
$handle pause
$handle resume
```

**Easy handle upload callback (separate interface)**

```tcl
$handle configure -readproc procedureName
```

# MIMEREADER METHODS

The `::curl::MimeReader` base class implements the protocol methods
`read`, `size` and `seek`. Each calls a corresponding source method and
translates its result. Create one instance per independent source.

- **readBytes num_bytes** is the only method a typical subclass implements.
  Return up to `num_bytes` bytes. Every nonempty result is payload, even
  a string such as `eof` or `status eof data {}`. Return `""` when the part
  is exhausted. Encode text before splitting the resulting bytes into chunks.
- **sourceSize** defaults to `-1` for an unknown length. Override it to return
  the total number of source bytes as a nonnegative integer. A length
  of zero describes an empty part.
- **seekSource offset origin** defaults to `2` for an unsupported seek. Return
  `0` on success or `1` on failure, as with Tcl's `catch`. The signed
  offset counts bytes from the start (`set`), current position (`cur`)
  or end (`end`). A redirect may require a rewind with `seek 0 set`.

For example, a reader backed by a seekable channel can implement
`seekSource` by translating the origins and returning the result of `catch`.

```tcl
method seekSource {offset origin} {
    set origins [dict create set start cur current end end]
    return [catch {seek $channel $offset [dict get $origins $origin]}]
}
```

**Nonblocking and advanced sources**

An empty channel read can mean that input is temporarily unavailable.
For these sources, override the protocol method `read {num_bytes}` and
return a dictionary with `status` and `data`. For example, the channel
reader above can check for EOF after an empty read and pause until more
input arrives.

```tcl
method read {num_bytes} {
    set bytes [my readBytes $num_bytes]
    if {[string length $bytes]} {
        return [dict create status ok data $bytes]
    }
    if {[eof $channel]} {
        return [dict create status eof data {}]
    }
    return [dict create status pause data {}]
}
```

See **PAUSING AND RESUMING** for how to restart a paused transfer.

**Updating earlier subclasses**

Rename methods that return raw bytes, a numeric length or a numeric seek
result from `read`, `size` and `seek` to `readBytes`, `sourceSize` and
`seekSource`, respectively. Rename a `readResult` override to `read` and
change any calls to `my read` inside it to `my readBytes`. Keep registering
the object with `readproc [list $reader]`.

# MIME CALLBACK PROTOCOL

Every reader implements the same three operations. The application
supplies the command name and any fixed arguments. TclCurl appends the
operation and its arguments.

```text
Application supplies          TclCurl appends
reader ?fixedArg ...?         size
reader ?fixedArg ...?         read num_bytes
reader ?fixedArg ...?         seek offset origin
```

With no fixed arguments, the procedure signature is
`proc reader {operation args} { ... }`. The procedure uses `operation`
to select the action. Tcl collects the remaining arguments in the list
`args`. The following calls show how Tcl binds the arguments and what
the reader can return.

```text
Call from TclCurl   operation  args     Possible results
reader size         size       {}       {size N} or unknown
reader read 4096    read       4096     dictionary with status and data
reader seek 0 set   seek       {0 set}  ok, cantseek, fail
```

**Passing application state to a direct callback**

The command name and its fixed arguments form a Tcl list called a
**command prefix**. TclCurl evaluates the completed command at global
scope. For example, registering `[list reader $source]` adds one
fixed argument, so the procedure signature becomes
`proc reader {source operation args} { ... }`. If `$source` is `file3`,
the call `reader file3 read 4096` binds `source` to `file3`, `operation`
to `read` and `args` to the one-element list `4096`.

**Operations**

In the calls below, `prefix` stands for the nonempty command prefix
registered with **readproc**. The reader returns its result to TclCurl,
which copies any payload into libcurl's buffer and reports its byte count.

- `prefix size` is called during configuration. Return `size N`, where N
  is a nonnegative integer representable by libcurl's `curl_off_t`, or
  `unknown`. N counts source bytes before MIME transfer encoding. A zero
  length describes an empty body. Invalid results or Tcl errors fail
  configuration and discard all pending POST data. Do not reset, configure,
  perform, duplicate, or destroy the handle from this callback.
- `prefix read num_bytes` is called when libcurl needs input. Return the
  dictionary described below with at most `num_bytes` bytes of data.
- `prefix seek offset origin` moves the input position. Origin is `set`,
  `cur`, or `end`; offset is a signed source-byte offset. Return `ok` after
  positioning the source, `fail` to fail the operation, or `cantseek` if
  seeking is unavailable and libcurl may try a workaround. Rewind is
  `seek 0 set`. Invalid results and Tcl errors fail seeking with a
  diagnostic. For known-length bodies, successful positions must stay
  between zero and N inclusive.

**The read result**

Return a Tcl dictionary with exactly two keys, `status` and `data`, in
either order. Only `status` signals the end of input. TclCurl never
searches the payload for a marker or calls a separate `eof` operation.

```text
status    data                     Meaning
ok        1 to num_bytes bytes     Send these bytes
eof       empty                    End this part
pause     empty                    Wait for the application to resume
abort     empty                    Abort the transfer with error 42
```

Return `[dict create status ok data $bytes]` for every nonempty chunk,
including the last one. Keep track of the next unsent byte between calls.
If TclCurl asks again after the last chunk, return
`[dict create status eof data {}]`. For a known length, libcurl may
stop requesting data as soon as it has received the declared byte count.

For example, the following results send the three letters `eof` and
then end the part on the next read.

```tcl
dict create status ok  data eof
dict create status eof data {}
```

Direct callbacks using the earlier tagged lists must change their results.
For example, replace `return [list data $bytes]` with
`return [dict create status ok data $bytes]` and `return eof` with
`return [dict create status eof data {}]`. An empty result is invalid.

TclCurl aborts the transfer if the result is malformed, the status is
unknown, the payload violates the size limits, or the reader raises a Tcl
error. An explicit `abort` yields `CURLE_ABORTED_BY_CALLBACK` (42).
Easy **perform** reports the diagnostic; an
**-errorbuffer** also receives it. Multi transfers retain their numeric
completion code; retrieving it with multi **getinfo** publishes the
diagnostic through **-errorbuffer**.

Unknown-length bodies may use HTTP chunked transfer. If the reader declares
a length, each chunk must fit both the requested byte count and the number
of bytes remaining in the part. Exceeding either limit or reporting EOF
early aborts the transfer with a diagnostic. The encoded length may still
be unknown, for example with quoted-printable encoding.

This protocol replaces the experimental MIME callback that received
only the requested byte count.

As with other body sources, the last source attribute wins. TclCurl owns
the retained command prefix, but the application owns any external stream
or Tcl state used by the command. No Tcl cleanup callback is invoked.
**duphandle** rejects pending callback-backed MIME bodies, including nested
ones: external stream state cannot be copied implicitly. External-state
cloning is not yet supported.

# PAUSING AND RESUMING

Return `[dict create status pause data {}]` to suspend reading. Retain the
current input position and resume from that position on the next call.
Once input is ready, call:

```tcl
$handle resume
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
tree is discarded. Keep a reader object alive until then. The application
must close its channels and release its own state. Reset, transfer
completion and cleanup do not invoke a Tcl resource-cleanup callback.

For declared lengths, provide exactly the stated number of source bytes.
Do not confuse a part's length with the complete multipart request length,
which includes headers and boundaries. Data must remain reproducible when
redirects or authentication require a rewind. A nonseekable producer can
return `cantseek`; this does not guarantee that replay will succeed.

# EXAMPLE: READING THREE BYTES

This direct callback sends the three ASCII bytes `ABC`. The global variable
`::remaining` keeps track of the bytes still to send between calls.

```tcl
proc readLetters {operation args} {
    switch -- $operation {
        size {return {size 3}}
        read {
            if {$::remaining eq ""} {
                return [dict create status eof data {}]
            }
            lassign $args num_bytes
            set bytes [string range $::remaining 0 [expr {$num_bytes - 1}]]
            set ::remaining [string range $::remaining $num_bytes end]
            return [dict create status ok data $bytes]
        }
        seek {return cantseek}
    }
}
```

Try the reader in a Tcl shell before making a transfer. Here each read
requests at most two bytes. Only the value of the `data` key goes
into the MIME part.

```tcl
set ::remaining ABC
readLetters size       ;# returns "size 3"
readLetters read 2     ;# returns "status ok data AB"
readLetters read 2     ;# returns "status ok data C"
readLetters read 2     ;# returns "status eof data {}"
```

To upload the part, set `url` to an endpoint that accepts multipart POSTs.
Reset the reader and give TclCurl its command name. TclCurl sets the
byte limit for each read and may stop after three bytes without asking
for EOF.

```tcl
package require TclCurl 8.1
set ::remaining ABC
set handle [curl::init]
try {
    $handle configure   -url        $url       \
                        -bodyvar    response   \
                        -httppost   [list name letters readproc readLetters]
    $handle perform
} finally {
    $handle cleanup
    unset ::remaining
}
```

For a fixed value, `[list name letters contents ABC]` is simpler. A reader
becomes useful when the application produces the bytes as they are needed.

# EXAMPLE: A TCLOO READER

The file `examples/mime_reader.tcl` defines two subclasses of
`::curl::MimeReader`. The channel reader implements only `readBytes`.
The byte reader also implements `sourceSize` and `seekSource`. Try the
inherited protocol methods from the root of the source tree.

```tcl
source examples/mime_reader.tcl
set reader [::mimeExample::ByteReader new ABC]
try {
    $reader size          ;# returns "size 3"
    $reader read 2        ;# returns "status ok data AB"
    $reader seek 0 set    ;# returns "ok"
    $reader read 3        ;# returns "status ok data ABC"
    $reader read 1        ;# returns "status eof data {}"
} finally {
    $reader destroy
}
```

For an upload, pass the object command as the part's reader. The following
example assumes that the classes are loaded and `url` is set.

```tcl
package require TclCurl 8.1
set handle [curl::init]
set reader [::mimeExample::ByteReader new ABC]
try {
    $handle configure   -url     $url     \
                        -bodyvar response \
                        -httppost [list name letters readproc [list $reader]]
    $handle perform
} finally {
    $handle cleanup
    $reader destroy
}
```

TclCurl retains the command prefix. The application owns the object and
must keep it alive as long as the part can be read or rewound. The
standalone example uses two instances to supply two parts independently.

# EXAMPLE: GENERATING A CSV REPORT

This reader generates `inventory.csv` from the names and sizes of files
in the current directory. It keeps the input paths in memory and encodes
one row at a time. Returning `unknown` for `size` lets it start sending
the header before it has looked up any file sizes.

This direct callback takes the name of a Tcl array as a fixed argument.
Each part can use its own array. The reader uses `upvar #0` to access that
array as `state` and saves any unsent bytes in `state(pending)`.

```tcl
proc inventoryReader {arrayName operation args} {
    upvar #0 $arrayName state
    switch -- $operation {
        size {return unknown}
        seek {return cantseek}
        read {
            lassign $args num_bytes
            if {$state(pending) eq ""} {
                if {$state(index) == [llength $state(paths)]} {
                    return [dict create status eof data {}]
                }
                set path [lindex $state(paths) $state(index)]
                incr state(index)
                set name [string map [list {"} {""}] [file tail $path]]
                set row [format {"%s",%s} $name [file size $path]]
                set state(pending) [encoding convertto utf-8 "$row\r\n"]
            }
            set last [expr {$num_bytes - 1}]
            set bytes [string range $state(pending) 0 $last]
            set state(pending) [string range $state(pending) $num_bytes end]
            return [dict create status ok data $bytes]
        }
    }
}
```

Encoding each row before splitting it keeps each chunk within the
`num_bytes` limit even for non-ASCII names. A short read is valid.
TclCurl asks again until the reader returns status `eof`.

```tcl
package require TclCurl 8.1
set ::report(paths) [glob -nocomplain -types f *]
set ::report(index) 0
set ::report(pending) "name,bytes\r\n"
set commandPrefix [list inventoryReader ::report]

set handle [curl::init]
try {
    $handle configure -url $url -bodyvar response \
        -httppost [list name report filename inventory.csv \
            contenttype text/csv readproc $commandPrefix]
    $handle perform
} finally {
    $handle cleanup
    unset ::report
}
```

For example, when TclCurl requests 1024 bytes, it calls
`inventoryReader ::report read 1024`. The first call returns just the
header. The next call generates the first file's row, if there is one.

# EXAMPLE: A SEEKABLE FILE SOURCE

The CSV reader returns `cantseek`. If a redirect requires a replay,
TclCurl may need to rewind the part. For an ordinary file upload, use
`[list name attachment file $path]`. The example below shows how to
implement seeking when the application manages the channel itself.

The reader starts at the beginning of a binary Tcl channel. Its `size`
operation measures the full length and restores the original position.
Its `seek` operation maps the protocol origins to Tcl's channel origins.

```tcl
package require TclCurl 8.1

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
            lassign $args num_bytes
            set bytes [chan read $channel $num_bytes]
            if {[string length $bytes]} {
                return [dict create status ok data $bytes]
            }
            if {[eof $channel]} {
                return [dict create status eof data {}]
            }
            return [dict create status pause data {}]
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
the transfer. The reader checks Tcl's `eof $channel` after an empty
channel read. A nonblocking channel can temporarily have no bytes
available. In that case the reader returns status `pause`. The application
must resume the transfer when the channel becomes readable.

# EASY READ CALLBACK

The easy handle's **-readproc** option predates the MIME protocol. TclCurl
passes the maximum number of bytes to the named procedure as its only
argument. Return the bytes directly or an empty byte sequence at EOF.
A Tcl error aborts reading. This example assumes that `::uploadChannel`
is an open, blocking binary channel.

```tcl
proc uploadReader {num_bytes} {
    global uploadChannel
    return [chan read $uploadChannel $num_bytes]
}
```

Do not return the integer `0` to signal EOF: it supplies the character `0`.
Never return more bytes than requested. If an upload length was configured,
ending input early may leave the server waiting for missing bytes. TFTP
uploads require full requested blocks except for the final block.

The easy **-readproc** interface has no `size`, `read` or `seek` operations.
It treats a dictionary as payload bytes. See **TclCurl(n)** for upload
configuration and the other callback options, including **-writeproc**,
**-progressproc**, and **-command**.

# SEE ALSO

TclCurl(n), tclcurl\_multi(n), curl\_mime\_data\_cb(3), curl\_easy\_pause(3)
