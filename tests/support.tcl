# --support.tcl
#
#

package require tcltest

namespace eval ::tclcurl::test {
    variable debug 0
    variable support_dir [file dirname [file normalize [info script]]]
}

namespace eval ::tclcurl::test::server {
    variable cached_http_identity
    variable cached_http_url
    variable cached_https_availability
    variable cached_https_url
    variable cached_ftp_availability
    variable cached_ftp_url
    variable cached_proxy_availability
    variable cached_proxy_url
    variable configured_http_server_script
}

namespace eval ::tclcurl::test::paths {
    variable configured_doc_root
    variable configured_ftp_root
    variable configured_https_cert_file
    variable configured_https_key_file
}

proc ::tclcurl::test::repo_root {} {
    variable support_dir
    return [file dirname $support_dir]
}

proc ::tclcurl::test::load_config {} {
    set confPath [file join [repo_root] tests tcl_conf.tcl]
    if {[file exists $confPath]} {
        source $confPath
    }
}

proc ::tclcurl::test::msgoutput_enabled {args} {
    puts stderr [join $args {}]
}

proc ::tclcurl::test::msgoutput_disabled {args} { }

proc ::tclcurl::test::configure_debug_output {{enabled 0}} {
    variable debug

    set debug [expr {$enabled ? 1 : 0}]
    if {$debug} {
        proc ::tclcurl::test::msgoutput args {
            ::tclcurl::test::msgoutput_enabled {*}$args
        }
    } else {
        proc ::tclcurl::test::msgoutput args {
            ::tclcurl::test::msgoutput_disabled {*}$args
        }
    }
    return $debug
}

proc ::tclcurl::test::build_library_candidates {} {
    set root [repo_root]
    lassign [split $::tcl_version "."] tcl_major tcl_minor
    load_config

    if {$tcl_major == 8} {
        if {[info exists ::tclcurl::test::conf::pkg_lib_file8]} {
            return [list [file join $root $::tclcurl::test::conf::pkg_lib_file8]]
        }
        return [glob -nocomplain [file join $root lib*TclCurl*.so]]
    } elseif {$tcl_major == 9} {
        if {[info exists ::tclcurl::test::conf::pkg_lib_file9]} {
            return [list [file join $root $::tclcurl::test::conf::pkg_lib_file9]]
        }
        return [glob -nocomplain [file join $root libtcl9*TclCurl*.so]]
    } else {
        puts "no supported shared library library model found"
    }

#    return [concat \
#        [glob -nocomplain [file join $root libtcl9*TclCurl*.so]] \
#        [glob -nocomplain [file join $root lib*TclCurl*.so]] \
#        [glob -nocomplain [file join $root lib*TclCurl*.dylib]] \
#        [glob -nocomplain [file join $root TclCurl*.dll]]]

    return ""
}

proc ::tclcurl::test::incompatible_build_libraries {} {
    set root [repo_root]
    lassign [split $::tcl_version "."] tcl_major tcl_minor

    if {$tcl_major == 8} {
        return [glob -nocomplain [file join $root libtcl9*TclCurl*.so]]
    } elseif {$tcl_major == 9} {
        return [glob -nocomplain [file join $root libTclCurl*.so]]
    }

    return ""
}

proc ::tclcurl::test::load_package {} {
    set loadErrors {}

    foreach libraryPath [build_library_candidates] {
        if {![catch {load $libraryPath Tclcurl} result options]} {
            set scriptPath [file join [repo_root] generic tclcurl.tcl]
            if {[file exists $scriptPath]} {
                source $scriptPath
            }
            ::tclcurl::test::msgoutput "TclCurl loaded from $libraryPath"
            package require TclCurl
            return
        }
        lappend loadErrors "$libraryPath: $result"
    }

    set incompatibleLibraries [incompatible_build_libraries]
    if {[llength $incompatibleLibraries] > 0} {
        error "found TclCurl build-tree libraries for a different Tcl ABI: [join $incompatibleLibraries {, }]. Use the Tcl shell selected by configure (for example, make test) or rebuild for Tcl $::tcl_version."
    }

    if {[llength $loadErrors] > 0} {
        error "unable to load the locally built TclCurl library: [join $loadErrors {; }]"
    }

    error "unable to find a locally built TclCurl library for Tcl $::tcl_version in [repo_root]"
}

proc ::tclcurl::test::env_or_default {name defaultValue} {
    if {[info exists ::env($name)] && $::env($name) ne {}} {
        return $::env($name)
    }
    return $defaultValue
}

proc ::tclcurl::test::range_fixture {{ntimes 8192}} {
    return [string repeat "0123456789abcdef" $ntimes]
}

proc ::tclcurl::test::negotiation_payload {} {
    return [string range [::tclcurl::test::range_fixture] 0 255]
}

proc ::tclcurl::test::normalizedBody {body} {
    set normalized [string map [list "\r\n" "\n" "\r" "\n"] $body]
    set lines {}
    foreach line [split $normalized "\n"] {
        if {$line eq {}} {
            continue
        }
        lappend lines $line
    }
    return [join $lines "\n"]
}

proc ::tclcurl::test::server::set_http_server_script {path} {
    variable configured_http_server_script
    set configured_http_server_script [file normalize $path]
    return $configured_http_server_script
}

proc ::tclcurl::test::server::http_server_script {} {
    variable configured_http_server_script

    if {[info exists configured_http_server_script] && \
        ($configured_http_server_script ne {})} {
        return $configured_http_server_script
    }

    set defaultScript [file join [::tclcurl::test::repo_root] testservers testserver.tcl]
    set scriptPath [::tclcurl::test::env_or_default TCLCURL_TEST_HTTP_SERVER_SCRIPT $defaultScript]
    return [file normalize $scriptPath]
}

proc ::tclcurl::test::server::base_url {{path {}}} {
    set base [::tclcurl::test::env_or_default TCLCURL_TEST_HTTP_BASE_URL "http://127.0.0.1:8990"]
    set base [string trimright $base /]
    if {$path eq {}} { return "${base}/" }
    return "${base}/[string trimleft $path /]"
}

proc ::tclcurl::test::server::ftp_base_url {{path {}}} {
    set base [::tclcurl::test::env_or_default TCLCURL_TEST_FTP_BASE_URL "ftp://127.0.0.1:8991"]
    set base [string trimright $base /]
    if {$path eq {}} { return "${base}/" }
    return "${base}/[string trimleft $path /]"
}

proc ::tclcurl::test::server::https_base_url {{path {}}} {
    set base [::tclcurl::test::env_or_default TCLCURL_TEST_HTTPS_BASE_URL "https://127.0.0.1:9443"]
    set base [string trimright $base /]
    if {$path eq {}} { return "${base}/" }
    return "${base}/[string trimleft $path /]"
}

proc ::tclcurl::test::server::proxy_base_url {{path {}}} {
    set base [::tclcurl::test::env_or_default TCLCURL_TEST_PROXY_BASE_URL "http://127.0.0.1:8992"]
    set base [string trimright $base /]
    if {$path eq {}} { return "${base}/" }
    return "${base}/[string trimleft $path /]"
}

proc ::tclcurl::test::https_cert_file {} {
    variable ::tclcurl::test::paths::configured_https_cert_file

    if {[info exists configured_https_cert_file] && ($configured_https_cert_file ne {})} {
        return $configured_https_cert_file
    }
    if {[info exists ::env(TCLCURL_TEST_HTTPS_CERT_FILE)] && $::env(TCLCURL_TEST_HTTPS_CERT_FILE) ne {}} {
        return [file normalize $::env(TCLCURL_TEST_HTTPS_CERT_FILE)]
    }

    return [file join [::tclcurl::test::repo_root] tests certs server.crt]
}

proc ::tclcurl::test::https_key_file {} {
    variable ::tclcurl::test::paths::configured_https_key_file

    if {[info exists configured_https_key_file] && ($configured_https_key_file ne {})} {
        return $configured_https_key_file
    }
    if {[info exists ::env(TCLCURL_TEST_HTTPS_KEY_FILE)] && $::env(TCLCURL_TEST_HTTPS_KEY_FILE) ne {}} {
        return [file normalize $::env(TCLCURL_TEST_HTTPS_KEY_FILE)]
    }

    return [file join [::tclcurl::test::repo_root] tests certs server.key]
}

proc ::tclcurl::test::https_credentials_available {} {
    return [expr {[file exists [https_cert_file]] && [file exists [https_key_file]]}]
}

proc ::tclcurl::test::https_public_key_pin {} {
    set openssl [auto_execok openssl]
    if {$openssl eq {} || ![file readable [https_cert_file]]} {
        error "openssl or HTTPS test certificate is unavailable"
    }
    set digest [exec {*}$openssl x509 -in [https_cert_file] -pubkey -noout | \
                     {*}$openssl pkey -pubin -outform DER | \
                     {*}$openssl dgst -sha256 -binary | \
                     {*}$openssl base64 -A]
    return "sha256//$digest"
}

proc ::tclcurl::test::set_https_cert_file {path} {
    variable ::tclcurl::test::paths::configured_https_cert_file
    set configured_https_cert_file [file normalize $path]
    return $configured_https_cert_file
}

proc ::tclcurl::test::set_https_key_file {path} {
    variable ::tclcurl::test::paths::configured_https_key_file
    set configured_https_key_file [file normalize $path]
    return $configured_https_key_file
}

proc ::tclcurl::test::set_doc_root {path} {
    variable ::tclcurl::test::paths::configured_doc_root
    set configured_doc_root [file normalize $path]
    return $configured_doc_root
}

proc ::tclcurl::test::doc_root {} {
    variable ::tclcurl::test::paths::configured_doc_root

    if {[info exists configured_doc_root] && ($configured_doc_root ne {})} {
        return $configured_doc_root
    }

    return [file normalize [env_or_default TCLCURL_TEST_DOC_ROOT "/tmp/tclcurl"]]
}

proc ::tclcurl::test::set_ftp_root {path} {
    variable ::tclcurl::test::paths::configured_ftp_root
    set configured_ftp_root [file normalize $path]
    return $configured_ftp_root
}

proc ::tclcurl::test::tls_package_available {} {
    return [expr {![catch {package require tls}]}]
}

proc ::tclcurl::test::ftp_root {} {
    variable ::tclcurl::test::paths::configured_ftp_root

    if {[info exists configured_ftp_root] && ($configured_ftp_root ne {})} {
        return $configured_ftp_root
    }
    if {[info exists ::env(TCLCURL_TEST_FTP_ROOT)] && $::env(TCLCURL_TEST_FTP_ROOT) ne {}} {
        return [file normalize $::env(TCLCURL_TEST_FTP_ROOT)]
    }

    return [doc_root]
}

proc ::tclcurl::test::ftp_reset_root {} {
    set root [ftp_root]
    catch {file delete -force $root}
    file mkdir $root
    return $root
}

proc ::tclcurl::test::curl_root {} {
    return [env_or_default CURL_ROOT {}]
}

proc ::tclcurl::test::curl_http_dir {} {
    set root [curl_root]
    if {$root eq {}} { return $root }
    return [file join $root tests http]
}

proc ::tclcurl::test::curl_server_built {} {
    set root [curl_root]
    if {$root eq {}} { return 0 }

    return [file isdirectory [file join $root tests server]]
}

proc ::tclcurl::test::server::url_endpoint_available {url} {
    if {![regexp {^(?:https?|ftp)://([^/:]+)(?::([0-9]+))?(/.*)?$} $url -> host port]} {
        return 0
    }
    if {$port eq {}} {
        if {[string match "ftp://*" $url]} {
            set port 21
        } else {
            set port 80
        }
    }
    if {[catch {set sock [socket $host $port]}]} { return 0 }
    close $sock

    return 1
}

proc ::tclcurl::test::server::http_server_identity {} {
    variable cached_http_identity
    variable cached_http_url

    set url [base_url server-info]
    if {[info exists cached_http_url] && $cached_http_url eq $url} {
        return $cached_http_identity
    }

    package require http
    set cached_http_url $url
    set cached_http_identity {}
    if {[catch {set token [::http::geturl $url -timeout 2000]}]} { return {} }
    try {
        if {[::http::status $token] eq "ok" && [::http::ncode $token] == 200} {
            switch -- [string trim [::http::data $token]] {
                server=native  { set cached_http_identity native }
                server=tclwire { set cached_http_identity tclwire }
            }
        }
    } finally {
        ::http::cleanup $token
    }
    return $cached_http_identity
}

proc ::tclcurl::test::server::http_server_available {} {
    return [expr {[http_server_identity] ne {}}]
}

proc ::tclcurl::test::server::tclwire_server_available {} {
    return [expr {[http_server_identity] eq "tclwire"}]
}

proc ::tclcurl::test::server::ftp_server_available {} {
    variable cached_ftp_availability
    variable cached_ftp_url

    set url [ftp_base_url]
    if {[info exists cached_ftp_availability] && \
        [info exists cached_ftp_url] && \
        $cached_ftp_url eq $url} {
        return $cached_ftp_availability
    }

    set cached_ftp_url $url
    set cached_ftp_availability [url_endpoint_available $url]
    return $cached_ftp_availability
}

proc ::tclcurl::test::server::https_server_available {} {
    variable cached_https_availability
    variable cached_https_url

    set url [https_base_url]
    if {[info exists cached_https_availability] && \
        [info exists cached_https_url] && \
        $cached_https_url eq $url} {
        return $cached_https_availability
    }

    set cached_https_url $url
    set cached_https_availability [url_endpoint_available $url]
    return $cached_https_availability
}

proc ::tclcurl::test::server::proxy_server_available {} {
    variable cached_proxy_availability
    variable cached_proxy_url

    set url [proxy_base_url]
    if {[info exists cached_proxy_availability] && \
        [info exists cached_proxy_url] && \
        $cached_proxy_url eq $url} {
        return $cached_proxy_availability
    }

    set cached_proxy_url $url
    set cached_proxy_availability [url_endpoint_available $url]
    return $cached_proxy_availability
}

proc ::tclcurl::test::with_easy_handle {varName body} {
    upvar 1 $varName handle

    set handle [curl::init]
    catch {uplevel 1 $body} result options
    catch {$handle cleanup}
    unset handle
    return -options $options $result
}

::tclcurl::test::configure_debug_output [::tclcurl::test::env_or_default TCLCURL_TEST_DEBUG 0]

::tcltest::testConstraint curl_http_dir [expr {[::tclcurl::test::curl_http_dir] ne {} && \
                                               [file isdirectory [::tclcurl::test::curl_http_dir]]}]
::tcltest::testConstraint curl_server_built [::tclcurl::test::curl_server_built]
::tcltest::testConstraint http_server [::tclcurl::test::server::http_server_available]
::tcltest::testConstraint tclwire_server [::tclcurl::test::server::tclwire_server_available]
::tcltest::testConstraint tls_package [::tclcurl::test::tls_package_available]
::tcltest::testConstraint https_credentials [::tclcurl::test::https_credentials_available]
::tcltest::testConstraint https_server [expr {[::tclcurl::test::tls_package_available] && \
                                              [::tclcurl::test::https_credentials_available] && \
                                              [::tclcurl::test::server::https_server_available]}]
::tcltest::testConstraint ftp_server [::tclcurl::test::server::ftp_server_available]
::tcltest::testConstraint proxy_server [::tclcurl::test::server::proxy_server_available]
