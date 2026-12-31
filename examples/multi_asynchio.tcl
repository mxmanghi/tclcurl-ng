#!/usr/bin/env tclsh
# Run with the local test server or pass one or more URLs on the command line.
package require TclCurl 8.1

# TclCurl appends a byte array to the -writeproc command prefix.
proc receive {easy block} {
    global bytes
    set size [string length $block]
    incr bytes($easy) $size
    puts "$easy got $size bytes of data"
}

# Called once per transfer, after libcurl has returned to Tcl.
proc completed {multi easy result} {
    global bytes failed pending finished
    set summary "$easy complete $bytes($easy) bytes"
    if {$result == 0} {
        puts "$summary, response [$easy getinfo responsecode]"
    } else {
        set message [curl::easystrerror $result]
        puts stderr "$summary, error $result ($message)"
        set failed 1
    }
    $multi removehandle $easy
    if {[incr pending -1] == 0} {set finished 1}
}

proc progress {easy dltotal dlnow ultotal ulnow} {
    global last
    # libcurl can report the same counters more than once.
    set counters [list $dltotal $dlnow $ultotal $ulnow]
    if {[info exists last($easy)] && $last($easy) eq $counters} {return}
    set last($easy) $counters
    set v_strings [lmap v {dltotal dlnow ultotal ulnow} {
        format "%s = %s" $v [set $v]
    }]
    # Until the size is known, only the running byte count is meaningful.
    if {$dltotal > 0} {
        lappend v_strings [format "(%.1f%%)" [expr {100.0 * $dlnow / $dltotal}]]
    }
    puts "$easy [join $v_strings]"
}

if {![llength $argv]} {
    set argv {http://127.0.0.1:8990/slow-chunked-data
              http://127.0.0.1:8990/slow-sized-data
              http://127.0.0.1:8990/slow-chunked-data
              http://127.0.0.1:8990/slow-sized-data
              http://127.0.0.1:8990/slow-chunked-data
              http://127.0.0.1:8990/slow-sized-data
              http://127.0.0.1:8990/server-info}
}

set failed 0
set handles {}
set multi [curl::multiinit]
try {
    $multi configure -eventloop 1 -completionproc completed
    foreach url $argv {
        set easy [curl::init]
        lappend handles $easy
        set bytes($easy) 0
        $easy configure -url          $url \
                        -writeproc    [list receive $easy] \
                        -progressproc [list progress $easy] \
                        -timeoutms    10000 \
                        -noprogress   0
        $multi addhandle $easy
        puts "$easy start $url"
    }
    set pending [llength $handles]
    set guard [after 15000 {set ::finished 0}]
    vwait ::finished
    if {!$finished} {error "Timed out waiting for $pending transfers"}
} finally {
    if {[info exists guard]} {after cancel $guard}
    $multi cleanup
    foreach easy $handles {
        $easy cleanup
    }
}
exit $failed
