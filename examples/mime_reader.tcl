#!/usr/bin/env tclsh
# Source this file to use the classes, or run it to upload two MIME parts.

package require TclCurl 8.1
namespace eval ::mimeExample {}

# A blocking binary channel only needs readBytes. The caller owns the channel.
oo::class create ::mimeExample::ChannelReader {
    superclass ::curl::MimeReader
    variable channel

    constructor {ch} {set channel $ch}

    method readBytes {num_bytes} {
        return [chan read $channel $num_bytes]
    }
}

# A seekable source backed by a Tcl byte array. Encode text before passing
# it to the constructor so the position and read limit both count bytes.
oo::class create ::mimeExample::ByteReader {
    superclass ::curl::MimeReader
    variable bytes position

    constructor {data} {
        set bytes $data
        set position 0
    }

    method sourceSize {} {
        return [string length $bytes]
    }

    method readBytes {num_bytes} {
        set last [expr {$position + $num_bytes - 1}]
        set chunk [string range $bytes $position $last]
        incr position [string length $chunk]
        return $chunk
    }

    method seekSource {offset origin} {
        switch -- $origin {
            set {set base 0}
            cur {set base $position}
            end {set base [string length $bytes]}
            default {return 1}
        }
        set target [expr {$base + $offset}]
        if {$target < 0 || $target > [string length $bytes]} {
            return 1
        }
        set position $target
        return 0
    }
}

if {[info exists ::argv0] && [file normalize [info script]] eq [file normalize $::argv0]} {
    set handle [curl::init]
    set first [::mimeExample::ByteReader new [encoding convertto utf-8 "First part"]]
    set second [::mimeExample::ByteReader new [binary format H* 00656f66ff]]
    try {
        $handle configure -url http://127.0.0.1:8990/request-inspect \
            -httppost [list name first readproc [list $first]] \
            -httppost [list name second readproc [list $second]] \
            -bodyvar response
        $handle perform
        puts $response
    } finally {
        $handle cleanup
        $first destroy
        $second destroy
    }
}
