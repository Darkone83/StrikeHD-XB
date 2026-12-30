// NV2A register combiner program for the HD edges filter. The words match the
// D3DPIXELSHADERDEF fields. Spelled out here so that the host test can run the
// same program without the SDK.
//
// Textures: t0 beside the corner, t1 above or below it, t2 opposite t0, and
// t3 opposite t1. Output color is t0. Output alpha is high only if t0==t1,
// t1!=t3 and t0!=t2, which is the Scale2x condition.
//
// Equal colors subtract to exactly zero. The closest two distinct levels in
// the VDP palette, shadow and highlight included, differ by 14/255. Three x4
// gains turn that into at least .77, far from the zero of an equal pair.
#pragma once
namespace edge {
typedef unsigned long Word;
// Register, input mapping and channel codes.
enum { Zero=0, T0=8, T1=9, T2=10, T3=11, R0=12, R1=13,
       One=0x20, MinusOne=0x40, Signed=0xc0, Invert=0x20, Alpha=0x10 };
enum { CdDot=1, AbDot=2, Times4=0x20, CdAlpha=0x40, AbAlpha=0x80 };
constexpr Word in(unsigned a,unsigned b,unsigned c,unsigned d) {
    return (Word)a<<24 | (Word)b<<16 | (Word)c<<8 | (Word)d;
}
constexpr Word out(unsigned ab,unsigned cd,unsigned sum,unsigned flags) {
    return (Word)flags<<12 | (Word)sum<<8 | (Word)ab<<4 | (Word)cd;
}
struct Stage { Word rgbIn, rgbOut, alphaIn, alphaOut; };
const Stage stages[8]={
    // r0=4*(t0-t1), r1=4*(t1-t3), t2=4*(t0-t2)
    { in(T0,One,T1,MinusOne), out(0,0,R0,Times4), 0, 0 },
    { in(T1,One,T3,MinusOne), out(0,0,R1,Times4), 0, 0 },
    { in(T0,One,T2,MinusOne), out(0,0,T2,Times4), 0, 0 },
    // Square each difference into one number.
    { in(R0|Signed,R0|Signed,R1|Signed,R1|Signed),
      out(R0,R1,0,AbDot|CdDot|AbAlpha|CdAlpha|Times4), 0, 0 },
    { in(T2|Signed,T2|Signed,0,0), out(T2,0,0,AbDot|AbAlpha|Times4), 0, 0 },
    // Amplify all three.
    { in(R0,One,0,0), out(R0,0,0,Times4),
      in(R1|Alpha,One,T2|Alpha,One), out(R1,T2,0,Times4) },
    // Both opposite pairs differ, and then the near pair matches.
    { 0, 0, in(R1|Alpha,T2|Alpha,0,0), out(R1,0,0,0) },
    { 0, 0, in(R1|Alpha,R0|Invert,0,0), out(R0,0,0,0) }
};
const Word StageCount=8 | 1<<8;           // Eight stages, one constant set.
const Word TextureModes=1 | 1<<5 | 1<<10 | 1<<15; // Four plain 2D lookups.
const Word FinalABCD=T0;                  // rgb=t0
const Word FinalEFG=(Word)(R0|Alpha)<<8;  // alpha=r0.a
const Word AlphaRef=0x66;                 // Changed corners give at least 0x97.
}
