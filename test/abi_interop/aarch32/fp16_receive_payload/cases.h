#ifndef FP16_RECEIVE_PAYLOAD_CASES_H
#define FP16_RECEIVE_PAYLOAD_CASES_H
#include <stdint.h>
_Float16 fixed_bits(unsigned bits);
_Float16 var_bits(unsigned bits, ...);
unsigned materialize_param(_Float16 h);
unsigned materialize_anon(unsigned tag, ...);
#endif
