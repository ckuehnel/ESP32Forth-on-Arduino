#pragma once

#include "ntc_app.h"

static cell_t ntc_callback = 0;

static const char ntc_source[] = R"NTCFORTH(
\ C++ supplies one temperature in whole tenths of a degree Celsius.
forth definitions
decimal

defer ntc-filter ( t10 -- t10 )
: ntc-unfiltered ( t10 -- t10 ) ;
' ntc-unfiltered is ntc-filter

5 constant ma5-size
create ma5-buffer ma5-size cells allot
variable ma5-index
variable ma5-count
variable ma5-sum

: ma5-reset ( -- )
  0 ma5-index !
  0 ma5-count !
  0 ma5-sum ! ;

: ma5 ( t10 -- t10-avg )
  ma5-index @ cells ma5-buffer + { slot }
  ma5-count @ ma5-size = if
    slot @ negate ma5-sum +!
  else
    1 ma5-count +!
  then
  dup slot !
  ma5-sum +!
  ma5-index @ 1+ ma5-size mod ma5-index !
  ma5-sum @ dup abs
  ma5-count @ 2 / + ma5-count @ /
  swap 0< if negate then ;

ma5-reset

: ntc-filter-xt ( -- xt )
  [ ' ntc-filter >body ] literal @ ;

: ntc-filter-label ( xt -- addr len )
  dup ['] ntc-unfiltered = if drop s" raw" exit then
  dup 0<> if
    >name dup if exit then
    drop
  then
  drop s" custom" ;

\ Gain is dimensionless. Offset is set in degrees Celsius.
fvariable scale-m
fvariable scale-n

: scale-reset ( -- )
  1e scale-m sf!
  0e scale-n sf! ;

: scale ( t10 -- t10-scaled )
  s>f scale-m sf@ f*
  scale-n sf@ 10e f* f+
  fdup f0< if 0.5e f- else 0.5e f+ then
  f>s ;

scale-reset

: ntc-apply ( t10 -- )
  ntc-filter-xt { filter-xt }
  scale filter-xt catch ?dup if
    nip filter-xt ntc-filter-label ntc-filter-error
  else
    filter-xt ntc-filter-label ntc-present
  then ;

: ntc-interval! ( seconds -- )
  dup 1 < over 900 > or if
    drop ." Interval must be 1 to 900 seconds." cr exit
  then
  ntc-set-interval 0= if ." Timer initialization failed." cr then ;

' ntc-apply ntc-bind
)NTCFORTH";

#define USER_WORDS \
  X("ntc-bind", NTC_BIND, ntc_callback = n0; DROP) \
  X("ntc-hardware-init", NTC_HARDWARE_INIT, ntcInitialize()) \
  X("ntc-service", NTC_SERVICE, if (ntc_callback && ntcPoll()) { PUSH ntc_raw_t10; w = ntc_callback; JMPW; }) \
  X("ntc-present", NTC_PRESENT, ntcPresent(n2, c1, n0); DROPn(3)) \
  X("ntc-filter-error", NTC_FILTER_ERROR, ntcPresent(ntc_raw_t10, c1, n0, n2); DROPn(3)) \
  X("ntc-set-interval", NTC_SET_INTERVAL, n0 = setInterval(n0) ? -1 : 0) \
  X("ntc-interval@", NTC_GET_INTERVAL, PUSH intervalSeconds) \
  X("ntc-debug-on", NTC_DEBUG_ON, ntc_debug = true) \
  X("ntc-debug-off", NTC_DEBUG_OFF, ntc_debug = false) \
  X("ntc-debug?", NTC_DEBUG_GET, PUSH (ntc_debug ? -1 : 0)) \
  X("ntc-log-on", NTC_LOG_ON, ntc_log = true) \
  X("ntc-log-off", NTC_LOG_OFF, ntc_log = false) \
  X("ntc-console-write", NTC_CONSOLE_WRITE, ntcConsoleWrite(b1, n0); DROPn(2)) \
  X("ntc-source", NTC_SOURCE, PUSH ntc_source; PUSH sizeof(ntc_source) - 1)
