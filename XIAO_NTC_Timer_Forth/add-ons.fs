\ Add-ons for Forth example

: scale-set ( m n - )
	scale-n sf!
	scale-m sf! ;

\ An EMA filter computes an exponential moving average. 
\ It smooths fluctuations by combining each new measurement with the previous filtered value:
\ y(k) = y(k-1} + alpha*(x(k)-y(k-1)) with alpha = 0.25

variable ema-state
variable ema-ready

: ema-reset ( -- )
  0 ema-ready ! ;

: ema ( t10 -- t10-avg )
  100 *
  ema-ready @ if
    ema-state @ - 4 / ema-state +!
  else
    ema-state !
    -1 ema-ready !
  then
  ema-state @ dup abs 50 + 100 /
  swap 0< if negate then ;
  