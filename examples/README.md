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
