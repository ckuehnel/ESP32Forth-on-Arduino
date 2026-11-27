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
