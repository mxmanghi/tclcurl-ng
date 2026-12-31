---
title: TclCurl Multi Interface
section: n
date: 21 Dec 2026
source: TclCurl 8.1.0
volume: TclCurl Easy Interface
---

# NAME

TclCurl - Perform multiple simultaneous URL transfers with the TclCurl multi interface.

# SYNOPSIS

```tcl
curl::multiinit
curl::multistrerror errorCode
```

```tcl
multiHandle addhandle easyHandle
multiHandle removehandle easyHandle
multiHandle configure ?option value ...?
multiHandle perform
multiHandle active
multiHandle getinfo
multiHandle cleanup
multiHandle auto ?-command command?
```

# DESCRIPTION

TclCurl's multi interface provides capabilities that are distinct from those
of the easy interface. In particular, it is designed to:

- Provide a "pull" interface, in which the application decides when and how
  data transfers are driven.
- Support multiple simultaneous transfers within the same thread.
- Allow Tk applications to remain responsive while transfers are in progress.

On Unix, you can leave transfers to Tcl's event loop by enabling
**-eventloop** before adding easy handles. See **tclcurl\_multi\_asynchio(n)**
for a complete example.

# BLOCKING

Some operations still use blocking code even when the multi interface is used.
You should be aware of the following current limitations:

- Name resolution on non-Windows systems unless c-ares is used.
- GnuTLS SSL connections.
- Active FTP connections.
- HTTP proxy CONNECT operations.
- SOCKS proxy handshakes.
- `file://` transfers.
- TELNET transfers.

# curl::multiinit

This procedure must be called first. It returns a `multiHandle`, which you use
to invoke the TclCurl multi-interface procedures. Each call to `multiinit`
MUST have a corresponding call to `cleanup` when the operation is complete.

**RETURN VALUE**

The `multiHandle` to use.

# multiHandle addhandle easyHandle

Each individual transfer is represented by an easy handle. You must create the
easy handle, configure it with the appropriate options, and then add it to the
multi stack with the `addhandle` command.

If the easy handle is not configured to use a shared or global DNS cache, it
will use the DNS cache shared by all easy handles associated with the same
multi handle.

An easy handle can belong to only one multi handle. While attached, its
`configure`, `setopt`, `perform`, `reset`, `duphandle`, and `cleanup`
commands return an error. Completion alone does not release membership;
use `removehandle` first.

Multi commands invoked recursively from a libcurl transfer callback return
an error. Schedule membership changes after the callback returns.

`multiHandle` is the value returned by the `curl::multiinit` call.

**RETURN VALUE**

Possible return values are:

`-1`
:   The handle was added to the multi stack. Call `perform` soon.

`0`
:   The handle was added successfully.

`1`
:   Invalid multi handle.

`2`
:   Invalid easy handle.

`3`
:   Out of memory.

`4`
:   Transfer preparation or an internal operation failed.

`7`
:   The easy handle is already attached or otherwise busy.

`10`
:   Adding this handle would mix completion callbacks and manual
    result collection on the same event-driven multi handle.

# multiHandle removehandle easyHandle

When a transfer is complete, or when you want to stop a transfer before it is
complete, you can use the `removehandle` command. Once removed from the multi
handle, the easy handle can again be used with other easy-interface
operations.

Note that when a transfer completes, the easy handle remains associated with
the multi stack. You must remove it explicitly before cleaning it up or
reconfiguring it and adding it again to the multi handle for another
transfer.

**RETURN VALUE**

Possible return values are:

`0`
:   The handle was removed successfully.

`1`
:   Invalid multi handle.

`2`
:   Invalid easy handle.

`3`
:   Out of memory.

`4`
:   You found a bug in TclCurl.

# multiHandle configure

**-eventloop**
:   Set this boolean option to `1` to let Tcl socket events and timers
    drive transfers on Unix. The default is `0`. Change it only when no
    easy handles are attached. The `perform`, `active` and `auto` commands
    are unavailable while this option is enabled.

**-completionproc**
:   After enabling **-eventloop**, set a default Tcl command prefix on
    the empty multi handle. An easy handle can supply its own prefix.
    TclCurl appends the multi handle, easy handle and transfer result
    code once per completed transfer. See **tclcurl\_multi\_asynchio(n)**.

**-pipelining**
:   Pass `1` to enable this option or `0` to disable it. When enabled,
    TclCurl will attempt to use HTTP pipelining where possible for transfers
    associated with this multi handle.

    In practice, if you add a second request that can reuse an existing
    connection, that request may be sent on the same connection instead of
    being executed in parallel on a separate one.

**-maxconnects**
:   Pass a number which will be used as the maximum amount of simultaneously
    open connections that TclCurl may cache. The default is `10`. TclCurl may
    enlarge the cache so that it can hold up to four times the number of easy
    handles added to the multi handle.

    By setting this option, you can prevent the cache size from growing beyond
    the limit set by you. When the cache is full, curl closes the oldest one
    in the cache to prevent the number of open connections from increasing.

    This option applies only to multi handles. When using the easy interface,
    use the easy handle's own `maxconnects` option instead.

# multiHandle perform

In the default mode, adding easy handles to the multi stack does not start
any transfer. Invoke `perform` to drive the transfers explicitly.

When `perform` is called, TclCurl advances the transfers for the easy handles
in the multi stack that are currently ready for I/O. As data is sent or
received, TclCurl may invoke the callbacks configured on the individual easy
handles, such as read, write, progress, header, or debug callbacks, according
to the state of each transfer. Depending on the state of the transfers, this
may involve all handles, some of them, or none.

If, after a call to `perform`, the number of running handles has changed from
the previous call, or is lower than the number of easy handles added to the
multi handle, one or more transfers are no longer running. In that case, you
can call `getinfo` to obtain information about each completed transfer. If an
added handle fails very quickly, it may never be counted as running.

**RETURN VALUE**

If everything goes well, this command returns the number of running handles,
or `0` if all transfers are complete. In case of error, it returns the error
code.

This command reports only errors related to the multi stack as a whole.
Individual transfers may still have failed even when `perform` itself returns
successfully.

# multiHandle active

Use the `active` command to determine whether any of the easy handles are
currently ready to transfer data before invoking `perform`. It returns the
number of transfers that are currently active.

**RETURN VALUE**

The number of active transfers, or `-1` in case of error.

# multiHandle getinfo

This command raises an error when **-completionproc** owns the queue.
The individual easy handles' `getinfo` commands remain available.

This procedure returns a small amount of information about transfers in the
multi stack. For more detailed information, use the
`getinfo` command on the individual easy handles.

**RETURN VALUE**

A list with the following elements:

- the `easyHandle` to which the information applies
- the state of the transfer, `1` if it is complete
- the transfer exit code, `0` if no error occurred
- the number of messages still in the info queue

If there are no messages in the queue, this command returns `{"" 0 0 0}`.

# multiHandle cleanup

Cleanup detaches the remaining easy handles and releases their transfer
resources. Their Tcl commands remain available for reset or reuse. Deleting
the multi command from a transfer callback defers destruction until libcurl
returns and removes its automatic-transfer event source and queued events.

This procedure must be the last one called for a multi stack. It is the
counterpart of `curl::multiinit` and must be called with the same
`multiHandle` that `curl::multiinit` returned.

# multiHandle auto ?-command command?

With this command, Tcl's event loop takes care of periodically invoking
`perform` for you. Before using it, you must already have added at least one
easy handle to the multi handle.

The `-command` option lets you specify a command to invoke after all easy
handles have finished their transfers. In practice, you should use this
command to perform the necessary cleanup of the handles. Otherwise, the
transferred files may not be complete.

This support is still experimental and may change without warning.

You can find a couple of examples at `examples/legacy/multi`.

# curl::multistrerror errorCode

This procedure returns a string describing the error code passed in the
argument.

# SEE ALSO

tclcurl(n), tclcurl\_multi\_asynchio(n), curl
