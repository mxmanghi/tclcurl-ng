---
title: tclcurl_multi_asynchio
section: n
date: 31 December 2026
source: TclCurl 8.1.0
volume: TclCurl Multi Interface
---

# NAME

tclcurl\_multi\_asynchio - Run concurrent TclCurl transfers from the Tcl event loop

# SYNOPSIS

```tcl
curl::multiinit
multiHandle configure -eventloop boolean
multiHandle configure -completionproc commandPrefix
easyHandle configure -writeproc commandPrefix
easyHandle configure -noprogress 0 -progressproc commandPrefix
easyHandle configure -completionproc commandPrefix
multiHandle addhandle easyHandle
multiHandle getinfo
multiHandle removehandle easyHandle
multiHandle cleanup
```

# INTRODUCTION

Single multi handles let a Tcl application transfer several files
concurrently. While waiting for a server to send data, an application
may also need to redraw a window, read another connection or service a
timer. How long it can afford to wait depends on all these activities and
that why a new asynchronous interface to multi transfer was developed
in order to overcome some limitation of the old one, which was still
experimental.

TclCurl's traditional `auto` command already lets a script start
transfers and return to the Tcl event loop. It installs an extra event
source that waits separately for activity on libcurl's sockets. During
that wait, other Tcl events can be delayed.

The **-eventloop** option lets Tcl's **notifier** watch libcurl's
sockets alongside the application's other file descriptors. Tcl can
then decide how long to wait using both libcurl's next deadline and
the application's own timers.

The manual interface and `auto` share the default setting,
**-eventloop 0**. Set **-eventloop 1** to use the notifier directly.

| Transfer status | Manual        | Legacy `auto` | `-eventloop 1` |
|-----------------|---------------|---------------|----------------|
| Progress        | `perform`     | TclCurl event | Tcl notifier   |
| Readiness       | `active`      | `select()`    | File handlers  |
| Timeout         | On `perform`  | Each pass     | Tcl timer      |
| Final command   | None          | `-command`    | None           |

**Transfer status legend**

- **Progress** identifies what prompts libcurl to advance transfers.
- **Readiness** shows how TclCurl detects when a socket can be read
  or written.
- **Timeout** shows when libcurl checks its deadlines. For `auto`,
  each pass means one check by TclCurl's event source.
- **Final command** indicates whether the script can specify a command
  to run once the entire group of transfers has finished.

All three modes use the same easy handles and completion queue.
They differ in how they use Tcl's event loop and which platforms
they support.

| Properties      | Manual        | Legacy `auto` | `-eventloop 1` |
|-----------------|---------------|---------------|----------------|
| Extra source    | No            | Yes           | No             |
| Results         | `getinfo`     | `getinfo`     | Callback/queue |
| Platforms       | Unix, Windows | Unix, Windows | Unix           |

**Properties legend**

- **Extra source** indicates whether TclCurl installs its own event
  source in addition to Tcl's built-in file and timer handlers.
- **Results** shows how to receive each transfer's result. With
  **-eventloop 1**, choose **-completionproc** or read the queue
  with `getinfo`.
- **Platforms** lists the systems where each mode is available. For a
  limitation of `active` and `auto` on Windows, see **PLATFORM SUPPORT
  AND LIMITATIONS**.

# THE TRADITIONAL MULTI INTERFACE

**Manual operation**

The application adds configured easy handles to the multi handle and
calls `$multi perform` to start the transfers. Each subsequent call
advances the transfers that are ready for I/O. Between calls, the script
can use `$multi active` to wait for socket activity. It must call
`perform` again even if the wait times out, so that libcurl can process
expired deadlines.

**Automatic operation**

After adding the easy handles, the script calls `$multi auto` to let
TclCurl take over this loop. TclCurl installs a Tcl event source and
advances the transfers once before returning to the script.
The source asks Tcl to return immediately from its normal
wait, then makes its own `select()` call on libcurl's sockets. That call
can wait for up to one second. While transfers are running, the source
queues a Tcl event to advance them after each successful check, including
a timeout.

Consider a Tk application with an animation due to update in 20 ms.
If the server is silent and TclCurl is waiting in `select()`, the
animation may have to wait for that call to return. The extra wait
only takes libcurl's sockets into account.

# THE TCL NOTIFIER AND LIBCURL

With **-eventloop 1**, TclCurl uses libcurl's socket and timer callbacks
to tell Tcl what to watch.

- When libcurl requests notification that a socket is readable or
  writable, TclCurl registers a Tcl file handler for that descriptor.
  It updates or removes the handler as libcurl's needs change.
- When libcurl supplies a deadline, TclCurl sets a Tcl timer for the
  multi handle. A new deadline replaces the previous one. Libcurl can
  also withdraw the timer when it has no pending deadline.
- When a socket becomes ready or the timer expires, TclCurl calls
  `curl_multi_socket_action()`. Libcurl performs the I/O, advances the
  affected transfers and reports any changes to its requirements.

In the Tk example, Tcl can now wake in time for the animation even if
no socket becomes ready. It can also service a libcurl timeout while
the server remains silent. TclCurl needs no separate event source or
`select()` call. Libcurl retains ownership of the sockets, so the script
has no Tcl channels to open, read or close for them.

# CHOOSING THE TRANSFER MECHANISM

**-eventloop 0** preserves the behaviour of existing scripts. Adding an
easy handle leaves it waiting for the application to call `perform` or
`auto`. Simply entering `vwait` or returning to the Tk main loop will
leave the transfer pending. Keep this setting if the script controls
when to call `perform` or relies on the final command supplied to `auto`.

For a new event-driven application on Unix, **-eventloop 1** lets Tcl
schedule transfers alongside the application's other events. Adding an
easy handle schedules its first transfer step. The script only needs to
keep the event loop running and collect the results.

Enabling this behaviour by default would change when existing scripts
start transfers and would make their calls to `perform`, `active` and
`auto` fail. Keeping it optional also preserves a common default on
Unix and Windows.

# CONFIGURING EVENT-DRIVEN TRANSFERS

The **-eventloop** option takes a Tcl boolean and applies to one multi
handle. Call `$multi configure -eventloop 1` **before** the first
`addhandle`. Libcurl can request its first timer as soon as the easy
handle is added, so the callbacks must already be in place. Even a
zero-delay timer waits until Tcl processes events.

While the option is enabled, `perform`, `active` and `auto` on this multi
handle raise Tcl errors. To switch back, remove all easy handles,
including completed ones, then call `$multi configure -eventloop 0`.
Changing the setting with any handles attached raises an error.

In a Tk application, return to the main loop. In a `tclsh` script,
`vwait` lets Tcl service file and timer events while the script waits
for a variable to change.

# STREAMING A RESPONSE

An easy handle's **-writeproc** receives the response body as a series
of byte arrays. TclCurl appends each array to the command prefix supplied
by the script. Use `-writeproc [list receive $easy]` to pass the handle
name as well, so the same procedure can distinguish concurrent transfers.

An HTTP response with chunked transfer encoding is still **one
transfer**. With the usual HTTP transfer decoding enabled, libcurl
removes the chunk framing. A write callback may receive part of a chunk
or data from several chunks. Its block size and the number of calls
cannot tell the script when the response is complete.

A transfer can succeed without delivering any body data. It can also
fail after delivering several blocks. Count bytes in the write callback
and check the final result separately before treating the data as
complete.

To monitor each download, set **-noprogress** to `0` and supply
`-progressproc [list progress $easy]`. TclCurl appends the four byte
counts `dltotal dlnow ultotal ulnow` to that prefix. One procedure can
then track all the handles without creating aliases.

`dlnow` and `ulnow` count bytes downloaded and uploaded so far.
`dltotal` and `ultotal` give the expected sizes, or zero when unknown.
For example, `dltotal` can start at zero and change when the response
headers arrive. Calculate `100.0 * $dlnow / $dltotal` only when
`dltotal` is positive. For a chunked response it can stay zero
throughout the transfer. Use **-completionproc** to detect completion
in either case.

# TRANSFER COMPLETION

**Using a callback**

Set **-completionproc** to a Tcl command prefix on each easy handle.
You can also supply a default on the empty multi handle after enabling
**-eventloop**. An easy handle's prefix takes precedence. An empty list
clears a prefix. Disabling **-eventloop** discards the multi default.

```tcl
$multi configure -eventloop 1 -completionproc completed
$easy configure -completionproc [list report "first request"]
```

For this easy handle TclCurl calls
`report "first request" $multi $easy $result`. For an easy handle
without its own prefix it calls `completed $multi $easy $result`.
TclCurl invokes the chosen command at global scope **once per completed
transfer**, including failures. A chunked response produces the same
single completion as any other response.

TclCurl calls the command after libcurl has returned to Tcl. At this
point the easy handle is still attached. The command can inspect the
transfer, call `$multi removehandle $easy` and reuse or clean up the
handle. Removal closes transfer files and publishes the body if you
configured **-bodyvar**. Errors in the command are reported as Tcl
background errors.

A zero `result` means libcurl succeeded. Use `curl::easystrerror $result`
for a nonzero result. For HTTP, inspect `$easy getinfo responsecode`
separately. You can also query `effectiveurl` and `totaltime` on the
easy handle.

**Using the traditional completion queue**

Choose one way to receive results for all easy handles attached to an
event-driven multi handle. With callbacks, TclCurl consumes the
completion messages and `$multi getinfo` raises an error. Adding a
handle that would mix the two modes also raises an error.

If no completion prefix is set, the script can read one message at a
time with `lassign [$multi getinfo] easy done result left`. An empty
queue returns `{{} 0 0 0}`. The last field counts queued messages,
not outstanding transfers. Read the result before removing the handle.
See **tclcurl\_multi(n)** for the full queue interface.

# EXAMPLES

**Three concurrent streams with per-handle callbacks**

Run `tclsh examples/multi_stream.tcl` from the source tree with the
TclWire test application running. An optional argument sets the base
URL. The script adds three easy handles to one multi handle. Each
sends its own label as a URL-encoded `id` query parameter.

The `/multi-stream` route divides a 256-byte fixture into 20 pieces.
It sends one numbered line per HTTP chunk, 50 ms apart, echoing the
decoded label on every line. For example, the URL parameter
`id=blue%20%2B%20green` produces output like this, interleaved with
the other requests.

```text
curl1  id=blue + green part=01/20 data=0123456789ab
curl1  id=blue + green part=02/20 data=cdef012345678
...
curl1  blue + green complete (HTTP 200, 20 records)
```

The write and progress prefixes bind the easy handle. Each stream has
its own line buffer and prints a progress report after at least 256
more bytes arrive. The completion prefix binds the request label. The
last completion wakes the script from `vwait`. The 15-second timer
bounds the wait in case an expected result never arrives.

```tcl
package require TclCurl 8.1

# The total length of a chunked response may be unknown.
proc progress {easy dltotal dlnow ultotal ulnow} {
    global nextReport
    if {$dlnow >= $nextReport($easy)} {
        puts "$easy  progress $dlnow bytes received"
        set nextReport($easy) [expr {$dlnow + 256}]
    }
}

# A write may split a line or contain several lines.
proc receive {easy block} {
    global buffer records
    append buffer($easy) $block
    while {[set end [string first "\n" $buffer($easy)]] >= 0} {
        set line [string range $buffer($easy) 0 $end-1]
        set buffer($easy) [string range $buffer($easy) $end+1 end]
        incr records($easy)
        puts "$easy  $line"
    }
}

# TclCurl appends the multi handle, easy handle and final libcurl code.
proc completed {id multi easy result} {
    global buffer records pending failed finished
    set status [$easy getinfo responsecode]
    if {$result != 0} {
        puts stderr "$easy  $id failed: [curl::easystrerror $result]"
        set failed 1
    } elseif {$status != 200 || $records($easy) != 20 ||
              $buffer($easy) ne ""} {
        puts stderr "$easy  $id HTTP $status, $records($easy) records"
        set failed 1
    } else {
        puts "$easy  $id complete (HTTP $status, $records($easy) records)"
    }
    $multi removehandle $easy
    if {[incr pending -1] == 0} {
        set finished 1
    }
}

set base http://127.0.0.1:8990
if {$argc} {set base [string trimright [lindex $argv 0] /]}
set failed 0
set handles {}
set multi [curl::multiinit]
try {
    $multi configure -eventloop 1
    foreach id {{red team} {blue + green} {black & white}} {
        set easy [curl::init]
        lappend handles $easy
        set buffer($easy) {}
        set records($easy) 0
        set nextReport($easy) 256
        set url "$base/multi-stream?id=[curl::escape $id]"
        $easy configure -url $url -timeoutms 10000 -noprogress 0 \
            -progressproc [list progress $easy] \
            -writeproc [list receive $easy] \
            -completionproc [list completed $id]
        $multi addhandle $easy
        puts "$easy  GET $url"
    }
    set pending [llength $handles]
    set guard [after 15000 {set ::finished 0}]
    vwait ::finished
    if {!$finished} {error "Timed out waiting for $pending transfers"}
} finally {
    if {[info exists guard]} {after cancel $guard}
    $multi cleanup
    foreach easy $handles {$easy cleanup}
}
exit $failed
```

**One completion command for several URLs**

The script `examples/multi_asynchio.tcl` accepts arbitrary URLs. It
registers a shared callback with `$multi configure -eventloop 1
-completionproc completed`. The callback receives the easy handle
as its second argument and uses it to look up the byte count for
that transfer.

Run the script without arguments to compare two downloads of the
same 256-byte fixture. The test server sends 10 bytes, waits 50 ms
and sends the remaining 246. With `/slow-chunked-data`, `dltotal`
stays zero. With `/slow-sized-data`, the server declares
`Content-Length: 256`, so the progress command can report 3.9% after
10 bytes and 100% after 256. Buffering can combine both writes into
one update. The script omits repeated reports of unchanged counters.

# CALLBACKS, CANCELLATION AND CLEANUP

Callbacks run on the Tcl event loop thread. Keep them short. While
libcurl is calling **-writeproc** or **-progressproc**, the multi handle
is busy and rejects recursive commands. Change the set of transfers from
**-completionproc**, which runs after libcurl has returned.

To stop a transfer early, call `$multi removehandle $easy` and remove
that handle from the application's count of outstanding transfers.
Early removal does not deliver a completion callback.
The multi handle's `cancel` command is reserved and raises an error in
TclCurl 8.1.

If libcurl reports a failure of the multi handle itself, TclCurl stops
watching sockets and timers, reports a Tcl background error and rejects
further `addhandle` calls. Clean up the multi handle and create a new one.

`$multi cleanup` cancels the timer, removes socket watches and detaches
any remaining easy handles. Their Tcl commands remain available for reuse
or cleanup.

# PLATFORM SUPPORT AND LIMITATIONS

The socket handlers require the Unix notifier. On Windows, enabling
**-eventloop** raises a Tcl error.

On Windows, `active` and `auto` use Winsock's `select()`. Libcurl can
temporarily have no sockets to monitor even while transfers are running.
When all socket sets are empty, Winsock reports `WSAEINVAL`. In that
case `auto` queues no event to advance the transfers, so they may stall.
A script driving the multi handle manually can use a Tcl timer to call
`perform` again even when there is no socket activity.

All three mechanisms run transfers in the calling thread. Blocking
operations, including local file transfers, can still delay other
events. See the **BLOCKING** section of **tclcurl\_multi(n)**.

# SEE ALSO

tclcurl\_multi(n), tclcurl(n), tclcurl-callbacks(n), after(n), vwait(n),
Tcl\_CreateFileHandler(3), curl\_multi\_socket\_action(3)
