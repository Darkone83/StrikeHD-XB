#ifndef Z80_Z80_H_
#define Z80_Z80_H_

#include "rx_types.h"

typedef struct z80 z80;
struct z80 {
  uint8_t (*read_byte)(void*, uint16_t);
  void (*write_byte)(void*, uint16_t, uint8_t);
  uint8_t (*port_in)(z80*, uint8_t);
  void (*port_out)(z80*, uint8_t, uint8_t);
  void* userdata;

  unsigned long cyc; // cycle count (t-states)
  uint8_t r; // memory refresh, counts instructions

  // Everything from pc on must match for two moments to be the same state.

  uint16_t pc, sp, ix, iy; // special purpose registers
  uint16_t mem_ptr; // "wz" register
  uint8_t a, b, c, d, e, h, l; // main registers
  uint8_t a_, b_, c_, d_, e_, h_, l_, f_; // alternate registers
  uint8_t i; // interrupt vector

  // flags: sign, zero, yf, half-carry, xf, parity/overflow, negative, carry
  bool sf, zf, yf, hf, xf, pf, nf, cf;

  uint8_t iff_delay;
  uint8_t interrupt_mode;
  uint8_t int_data;
  bool iff1, iff2;
  bool halted;
  bool int_pending, nmi_pending;
};

void z80_init(z80* const z);
void z80_step(z80* const z);

// Execute whole instructions until at least `stop` cycles have passed and
// return the exact count. Once the program repeats a complete state without
// any outside effect, skip whole repeats. A skip can pass `stop` but always
// ends before `horizon`, the first cycle at which something outside the CPU
// can change. If the loop reads the sound chip status, status_room() gives
// the earlier limit for that. Both limits count from the start of the call.
uint32_t z80_run(z80* const z, uint32_t stop, uint32_t horizon,
                 uint32_t (*status_room)(void));
// Something outside the CPU changed, or the CPU did something with an outside
// effect. Drop the state that z80_run compares against.
void z80_disturb(void);

void z80_gen_nmi(z80* const z);
void z80_gen_int(z80* const z, uint8_t data);

#endif // Z80_Z80_H_
