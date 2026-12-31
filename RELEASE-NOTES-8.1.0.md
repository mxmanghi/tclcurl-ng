# tclcurl-ng 8.1.0 release notes

Changes since [8.0.4](ChangeLog), released 8 November 2026.

TclCurl 8.1.0 lets applications build nested MIME messages, stream individual
parts from Tcl, and drive concurrent transfers through the Unix Tcl event
loop. Applications can track progress by easy handle and receive a
callback when each transfer finishes. This release adds OAuth 2.0 bearer
authentication, public-key pinning and in-memory client credentials.
It also fixes redirect protocol selection and makes transfer ownership
explicit when handles are copied or reused.

## Upgrading from 8.0.4

| If you use… | What to change |
| --- | --- |
| A system or bundled libcurl | Use **libcurl 7.85.0 or later**. The previous configure check targeted 7.21.7. Check the headers, library and `curl-config` used by the build. |
| `--enable-deprecated-code=7.56` | Remove `7.56` or `v7.56` from the list. The old form API has been removed, including from `all`. Use the MIME-backed `-httppost` interface. |
| Easy handles in a multi transfer | Call `$multi removehandle $easy` before reconfiguring, duplicating, resetting, directly performing or cleaning up the easy handle. This applies even after completion. |
| Progress callbacks | A procedure name still receives four byte counts. TclCurl now interprets `-progressproc` as a Tcl command prefix. Quote a literal command name containing whitespace or Tcl list syntax with `[list $name]`. |
| Callbacks that modify a multi handle | The multi handle rejects recursive commands during libcurl callbacks such as `-writeproc` and `-progressproc`. Defer changes until libcurl returns. In event-loop mode, you can make them directly in `-completionproc`. |
| Separate protocol lists for requests and redirects | Review both lists. The fix to `-redirprotocols` changes the effective restrictions for scripts affected by the previous bug. |
| Recovery after a malformed MIME part | Rebuild the entire POST body before retrying. A configuration failure clears previously queued parts too. |

## Multipart messages and streaming uploads

### Build nested messages with `-httppost`

Each `-httppost` appends one root part. Two new attributes control the
structure and encoding of the message.

- **`subparts`** accepts an ordered list of child descriptions, each using
  the same attribute/value syntax as a root part. Nesting can extend 64
  child levels below the root parts. Libcurl generates the boundaries.
- **`encoder`** selects `binary`, `8bit`, `7bit`, `base64` or
  `quoted-printable` for a leaf part. Libcurl supplies the transfer-encoding
  header. The `7bit` check can fail during transfer if the source contains
  non-ASCII bytes. Quoted-printable output can require chunked transfer.

For example, an existing easy handle can send a form field containing a
plain-text report and a binary attachment together.

```tcl
set summary [list contents "Daily report" contenttype text/plain]
set attachment [list buffer $bytes filename report.bin \
                     contenttype application/octet-stream encoder base64]
$easy configure -httppost [list name report contenttype multipart/mixed \
                               subparts [list $summary $attachment]]
```

Within a part, the last body source wins. This applies to `contents`,
`buffer`, `file`, `filecontent`, `subparts` and `readproc`. Setting
`contenttype` alone does not create child parts.

### Supply a part on demand

The new **`readproc`** part attribute accepts a Tcl command prefix.
Applications can upload data while generating it, even when the final
length is unknown. Different parts can have independent readers.

For a blocking binary channel, subclass **`::curl::MimeReader`** and
implement just `readBytes`. Return at most the requested number of bytes,
an empty byte sequence at end of input, or raise a Tcl error on failure.

```tcl
package require TclCurl 8.1

oo::class create ChannelReader {
    superclass ::curl::MimeReader
    variable channel
    constructor {ch} {set channel $ch}
    method readBytes {limit} {return [chan read $channel $limit]}
}

set reader [ChannelReader new $channel]
set easy [curl::init]
try {
    $easy configure -url $url -bodyvar response \
        -httppost [list name upload readproc [list $reader]]
    $easy perform
} finally {
    $easy cleanup
    $reader destroy
}
```

The caller supplies `url` and an open binary `channel`, and remains
responsible for closing the channel. Implement `sourceSize` to declare
a byte length and `seekSource` to support repositioning, for example
when a redirect requires replaying an upload.

A Tcl procedure, command prefix or object can also implement the three
operations directly.

| Reader operation | Expected result |
| --- | --- |
| `size` during configuration | `{size N}` for a known byte count or `unknown` |
| `read limit` | A dictionary with `status` and `data`. Use `ok` with a nonempty byte sequence, or `eof`, `pause` or `abort` with empty data. |
| `seek offset origin` | `ok`, `fail` or `cantseek`. The origin is `set`, `cur` or `end`. |

Separating status from data preserves arbitrary binary content, including
literal bytes that spell `eof`. TclCurl checks chunk sizes and declared
lengths, rejects premature EOF and reports malformed results or Tcl errors.
Synchronous `perform` reports reader failures directly. Multi transfers
can preserve the reader diagnostic through `-errorbuffer`.

A reader can pause until input is ready. Make the data available before
calling `$easy resume`, which can invoke the reader immediately. A paused
synchronous `perform` still blocks, so use the multi interface when Tcl
events must supply more input.

The existing easy option **`-readproc`** still receives a byte limit and
returns raw bytes, with an empty result indicating EOF. The three-operation
protocol applies only to the **`readproc`** attribute inside a MIME part.

See the [callback manual](doc/tclcurl-callbacks.n.md) and
[runnable reader example](examples/mime_reader.tcl) for channel and
seekable byte-array implementations.

## Concurrent transfers and handle lifetime

### Unix event-loop integration

The default **`-eventloop 0`** preserves manual operation and the existing
`auto` command on Unix and Windows. On Unix, **`-eventloop 1`** lets Tcl's
notifier watch libcurl sockets and deadlines alongside the application's
other event sources. This avoids the separate `select()` wait used by
`auto`, which can delay GUI updates and timers.

Enable the option on an empty multi handle, add the easy handles and run
the Tcl event loop. TclCurl starts the transfers when Tcl processes
events. While this mode is active, the multi handle rejects `perform`,
`active` and `auto`. Remove all handles before switching modes. See the
[asynchronous multi manual](doc/tclcurl_multi_asynchio.n.md) for a
comparison of all three modes and their platform restrictions.

### Per-transfer completion

With `-eventloop 1`, choose one way to receive results for the whole multi
handle.

- **Callbacks.** Set a shared default with
  `$multi configure -eventloop 1 -completionproc completed` before adding
  handles. An easy handle's own `-completionproc` overrides that default.
  You can also give every easy handle its own prefix.
- **Polling.** Leave all completion prefixes unset and read results with
  `$multi getinfo` before removing each handle.

TclCurl rejects attempts to mix the two modes. While callbacks consume
the queue, `$multi getinfo` raises a Tcl error.

TclCurl appends `multi easy result` to the chosen prefix **once per
completed transfer**, including failures. A chunked response still yields
one completion. The callback runs after libcurl returns, with the easy
handle still attached. A zero result means libcurl succeeded. Check
`$easy getinfo responsecode` separately for the HTTP status, then call
`$multi removehandle $easy` before reusing or cleaning up the handle.
Early removal stops the transfer without a completion callback. The
multi `cancel` command remains reserved.

The [streaming example](examples/multi_stream.tcl) follows three
concurrent requests through 20 labelled records each, with separate
write and completion prefixes.

### Progress by easy handle

Use `-noprogress 0 -progressproc [list progress $easy]` to identify each
transfer without creating Tcl aliases. TclCurl appends the four byte
counts `dltotal dlnow ultotal ulnow` to the prefix. A duplicate inherits
the bound arguments, so rebind the handle name on the copy if needed.

The progress callback needs no special return value. A Tcl error in the
callback aborts the transfer. In event-loop mode, `-completionproc`
receives result 42 (`CURLE_ABORTED_BY_CALLBACK`). Synchronous
`$easy perform` raises a Tcl error with the same code as its result.

The [shared completion example](examples/multi_asynchio.tcl) downloads
the same 256 bytes with and without a `Content-Length` header. Both
downloads advance `dlnow`. The sized response supplies a `dltotal` of
256, so the script can display a percentage. The chunked response keeps
`dltotal` at zero. See the [example instructions](examples/README.md)
for sample output and a TclWire buffering caveat on Tcl 9.

### Ownership and cleanup

- An easy handle can belong to one multi handle at a time. Adding a busy
  handle returns multi error 7. Removing it through the wrong owner leaves
  the original membership intact.
- During synchronous execution or multi membership, the easy commands
  `configure`, `setopt`, `perform`, `reset`, `duphandle` and `cleanup`
  raise errors. `getinfo`, `pause` and `resume` remain available.
- Deleting a Tcl handle command inside a callback defers destruction until
  libcurl returns. Deleting an attached easy command safely removes its
  membership. Multi cleanup releases attached handles for reuse, cancels
  timers, removes socket watches and discards pending automatic-transfer
  events.
- Failed transfer preparation releases partially opened files and returns
  the easy handle to an idle state so the application can correct the
  configuration and retry.

### Independent duplicates

`duphandle` now rebuilds pending MIME trees, including nested parts,
in-memory bytes, headers, filenames and encoders. Resetting or destroying
the original leaves the copy usable. Duplication does not restore POST
data already discarded after a transfer or reset.

File-backed parts retain paths. Their contents are read from disk, and
duplication can fail if a file is no longer available. A failed copy
leaves the original intact. Pending parts backed by Tcl readers, including
nested readers, prevent duplication because TclCurl cannot copy external
stream state. Create an independent reader for each such upload.

Duplicates also maintain their own callback registrations, error buffers,
list settings and file streams. Each handle reopens its configured files.
Choose distinct output paths if both transfers must keep their results.

## Authentication and TLS

### OAuth 2.0 bearer tokens

Use **`-xoauth2bearer`** with the raw access token and select
**`-httpauth bearer`** for HTTP. Both `configure` and the corresponding
`setopt` names (`CURLOPT_XOAUTH2_BEARER` and `CURLOPT_HTTPAUTH`) work.

```tcl
$easy configure -xoauth2bearer $accessToken -httpauth bearer
```

Omit the `Bearer ` prefix. The application obtains and renews the token.
Setting the option again replaces it. For supported IMAP, LDAP, POP3 and
SMTP builds, also provide `-username`. TclCurl rejects `-proxyauth bearer`.

### TLS options

The linked libcurl version and TLS backend determine which capabilities
are available.

| Option | Behavior |
| --- | --- |
| `-pinnedpublickey` | Accept a PEM or DER public-key file, or one or more semicolon-separated `sha256//` pins. A mismatch fails the transfer with libcurl error 90. Keep host and peer verification enabled. |
| `-verifystatus` | Request verification of the server certificate's stapled OCSP response. |
| `-tls13ciphers` | Select TLS 1.3 cipher suites independently of `-sslcipherlist`. This setting alone does not require TLS 1.3. |
| `-ssloptions` | Supply a Tcl list of named flags. Each call replaces the set, an empty list clears it, and an unknown flag leaves the previous set intact. |
| `-sslcertblob` and `-sslkeyblob` | Supply the client certificate and private key as byte arrays. Use `-sslcerttype`, `-sslkeytype` and, for encrypted keys, `-keypasswd` as appropriate. |
| `-cainfoblob` | The existing in-memory CA option now shares the byte-array handling used for client credentials. Supply PEM CA certificates. Where supported this overrides `-cainfo`. |

Libcurl copies the blob bytes during configuration. The named SSL flags
are `allow_beast`, `no_revoke`, `no_partialchain`, `revoke_best_effort`,
`native_ca` and `auto_client_cert`. The build also recognizes `earlydata`
when it detects `CURLSSLOPT_EARLYDATA` in the selected headers. See the
[easy interface manual](doc/tclcurl.n.md) for backend restrictions and
the implications of each flag.

## Other fixes and maintenance

- **Redirect protocols.** In 8.0.4, both `-protocols` and `-redirprotocols`
  wrote to `CURLOPT_PROTOCOLS_STR`. The redirect list now goes to
  `CURLOPT_REDIR_PROTOCOLS_STR`, preserving the initial request policy.
  TclCurl also reports errors returned by the libcurl setter.
- **Option lists.** A common implementation manages HTTP headers, FTP
  quote commands, HTTP status aliases, mail recipients, address resolution
  and Telnet options. It avoids losing the existing list on a failed
  replacement and fixes a potential memory leak.
- **MIME errors.** Invalid descriptions, headers, lengths, encoders and
  child parts produce configuration diagnostics. TclCurl frees partially
  built trees and includes libcurl's error description when a setter fails.
- **Transfer state.** The binding separates persistent configuration from
  per-transfer resources, clears stale error-buffer contents and keeps
  header output separate from body callbacks. The multi interface uses
  shared command and option definitions for dispatch.

## Build, documentation and tests

- Configure checks the selected libcurl headers for optional features.
  The Unix build includes the notifier adapter, and the Visual C++ build
  includes the common asynchronous code.
- The package index finds `generic/tclcurl.tcl` in a build tree as well as
  the installed script beside the library. Use `package require TclCurl 8.1`
  to load both the extension and the TclOO reader class.
- The [README](README.md) consolidates Unix and Windows build instructions,
  including the Visual C++ and `nmake` workflow. Obsolete packaging files
  and separate Windows instructions have been retired.
- The new MIME callback and asynchronous multi manuals are available
  as man pages and HTML. The easy and [multi](doc/tclcurl_multi.n.md) manuals
  describe handle ownership and reuse. Historical scripts, including
  the multi examples, now live under [examples/legacy](examples/legacy).
- The test harness identifies native and TclWire servers through
  `/server-info` and runs server-specific cases only where supported.
  New coverage includes bearer token issuance and rejection, public-key
  matches and mismatches, nested and encoded multipart bodies, reader
  rewind and pause, concurrent uploads, cancellation, duplication,
  callback deletion, file recovery, socket readiness, timeouts,
  per-transfer completion and progress with known and unknown sizes.
  See [test setup](tests/TESTING.md) for local services and credentials.
