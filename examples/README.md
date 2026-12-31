# Examples

This directory contains runnable TclCurl examples extracted from the manual
page and aligned with the local test infrastructure used by the project.

# Starting the TclWire Test Server

Some examples use the HTTP routes implemented by the TclCurl test server
application.  The application lives at `tests/tclcurl_test_server.tcl` and is
loaded by TclWire through `tests/tclwire.toml`.

From a TclWire checkout, start the local services with:

```sh
tcl/tclwire.tcl --config /path/to/tclcurl-ng/tests/tclwire.toml \
                --logfile /tmp/tclwire.log \
                --dump-multipart-requests \
                --noftp-user-check \
                --certfile /tmp/certs/server.crt \
                --keyfile /tmp/certs/server.key
```

By default, this starts several local services, including an HTTP server on:

```text
http://127.0.0.1:8990/
```

The HTTP example in this directory uses the path:

```text
http://127.0.0.1:8990/tclcurl-man
```

That path is provided by the TclWire application and returns the HTML version
of the TclCurl manual from `doc/tclcurl.html`.

The older `testservers/` server code remains in the repository as a reference
implementation of the route behavior expected by the suite.

# Running the Basic HTTP GET Example

After the test server is running, open a second terminal in the root of the
source tree and run:

```sh
tclsh examples/http_get.tcl
```

The script performs a basic HTTP `GET` request, stores the returned document
in a Tcl variable, and prints:

- the TclCurl return code from `perform`
- the HTTP response code
- the number of downloaded bytes

If the request succeeds, the TclCurl return code is `0`, the HTTP response
code is `200`, and the downloaded body contains the HTML manual page served by
the local test server.

# Streaming concurrent transfers on Unix

The [labelled stream example](multi_stream.tcl) adds three easy handles
to one multi handle. From the TclCurl project root, start the HTTP
service in one terminal and run the example in a second terminal. These
commands assume a neighbouring TclWire checkout and a TclCurl build
for the same Tcl version as `tclsh`.

```sh
tclsh ../tclwire/tcl/tclwire.tcl --config tests/tclwire.toml --startservers http
```

```sh
TCLLIBPATH="$PWD" tclsh examples/multi_stream.tcl
```

Pass a base URL as the first argument to use another port. Each handle
requests `/multi-stream?id=...` with a different URL-encoded label.
TclWire echoes the decoded label on each of 20 numbered records. For
example, a request with `id=blue%20%2B%20green` produces lines like these.

```text
curl1  id=blue + green part=01/20 data=0123456789ab
curl1  id=blue + green part=02/20 data=cdef012345678
...
curl1  blue + green complete (HTTP 200, 20 records)
```

The handles can interleave. Each `-writeproc` collects complete lines
from incoming bytes. With `-progressproc [list progress $easy]`, one
procedure reports each handle's download progress in bytes even when
the total size is unknown. Each `-completionproc` receives the final
result, checks the response and removes its easy handle. The last
callback wakes the script from `vwait`.

## Using a shared completion callback

Run the [asynchronous multi example](multi_asynchio.tcl) with the local
test server running, or supply your own URLs.

```sh
TCLLIBPATH="$PWD" tclsh examples/multi_asynchio.tcl
TCLLIBPATH="$PWD" tclsh examples/multi_asynchio.tcl \
    http://127.0.0.1:8990/slow-chunked-data \
    http://127.0.0.1:8990/slow-sized-data
```

The first command starts three pairs of downloads and one request for
`/server-info`. The second runs a single pair. Both routes send the same
256 bytes in two writes, 50 ms apart. Only `/slow-sized-data` declares
the size in a `Content-Length` header. Compare the progress lines for
the two handles after the first 10 bytes and at the end.

```text
curl0 dltotal = 0 dlnow = 10 ultotal = 0 ulnow = 0
curl1 dltotal = 256 dlnow = 10 ultotal = 0 ulnow = 0 (3.9%)
curl0 dltotal = 0 dlnow = 256 ultotal = 0 ulnow = 0
curl1 dltotal = 256 dlnow = 256 ultotal = 0 ulnow = 0 (100.0%)
```

The order and number of progress reports can vary. TclWire versions
that still use `-encoding binary` for channel downloads buffer the
sized response under Tcl 9, so the first percentage may be 100%.
To see intermediate progress with those versions, run the server
under Tcl 8.6. The client can still use Tcl 9.

```sh
tclsh8.6 ../tclwire/tcl/tclwire.tcl --config tests/tclwire.toml --startservers http
```

Follow each handle name from `start` to one `complete` line. If a
transfer fails, the script reports its libcurl error, waits for the
remaining results and exits with status 1.

This script sets `-completionproc completed` once on the multi handle.
See the [asynchronous multi manual](../doc/tclcurl_multi_asynchio.n.md)
for details on per-handle overrides and completion delivery.

# Running the URL-Encoded GET Example

The file `examples/http_urlencoded.tcl` shows how to build a query string for
an HTTP `GET` request using `curl::escape` to encode form-style values safely.

Run it from the root of the source tree with:

```sh
tclsh examples/http_urlencoded.tcl
```

This script sends a request to the local test path:

```text
http://127.0.0.1:8990/request-inspect
```

The server responds with an inspection report that includes the HTTP method,
the request path, and the full request target, including the encoded query
string. This makes it easy to verify that the parameters were encoded and sent
as intended.

# Using a TclOO MIME Reader

Run the [MIME reader example](mime_reader.tcl) with the local HTTP server
running.

```sh
tclsh examples/mime_reader.tcl
```

The script posts two parts to `/request-inspect`. Each part has its own
`ByteReader` instance. The first sends the text `First part`. The second
sends the five bytes `00 65 6f 66 ff`, including a NUL and the letters
`eof`. Look for `part.2.body-hex=00656f66ff` in the response.

You can also `source examples/mime_reader.tcl` to load the classes without
starting a transfer. Both classes inherit from `::curl::MimeReader`,
which is available through `package require TclCurl 8.1`.

- `::mimeExample::ChannelReader` implements only `readBytes {num_bytes}`. It
  returns bytes from a blocking binary channel and an empty result at EOF.
- `::mimeExample::ByteReader` adds `sourceSize` and `seekSource` to report
  the length and replay the part after a redirect.

Register either object with `readproc [list $reader]`. TclCurl calls the
inherited `size`, `read` and `seek` methods directly. See the
[callback manual](../doc/tclcurl-callbacks.n.md) for a minimal subclass
and options for nonblocking sources.

# Notes

- The examples assume that TclCurl is available to `package require TclCurl`.
- Keep the document root configured in TclWire aligned with
  `TCLCURL_TEST_DOC_ROOT` when running server-backed tests that create or fetch
  static fixtures.
