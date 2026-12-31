#!/usr/bin/env tclsh
# Three concurrent requests to the TclWire /multi-stream fixture.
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
