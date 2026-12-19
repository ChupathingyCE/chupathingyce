/* xmmintrin.h: the native build's SSE intrinsics, our own. It replaces the
   compiler's <xmmintrin.h> for the decompiled sources on every target (x86
   and ARM alike) because the sources were written for MSVC 7.1, whose __m128
   is a union with members (.m128_f32[i]), not a vector type. Only the
   intrinsics the sources use are here (tools/portscan census), written with
   GCC/clang vector extensions or scalar code: correct, not tuned. */
#ifndef H2_NATIVE_XMMINTRIN_H
#define H2_NATIVE_XMMINTRIN_H

#include <math.h>

typedef float h2_v4sf __attribute__((vector_size(16)));
typedef int h2_v4si __attribute__((vector_size(16)));

typedef union __attribute__((aligned(16))) __m128 {
	h2_v4sf v;
	float m128_f32[4];
	unsigned long long m128_u64[2];
	signed char m128_i8[16];
	short m128_i16[8];
	int m128_i32[4];
	long long m128_i64[2];
	unsigned char m128_u8[16];
	unsigned short m128_u16[8];
	unsigned int m128_u32[4];
} __m128;

typedef union __attribute__((aligned(8))) __m64 {
	unsigned long long m64_u64;
	float m64_f32[2];
	signed char m64_i8[8];
	short m64_i16[4];
	int m64_i32[2];
	long long m64_i64;
	unsigned char m64_u8[8];
	unsigned short m64_u16[4];
	unsigned int m64_u32[2];
} __m64;

#define H2_SSE static inline __attribute__((always_inline))

#define _MM_HINT_T0 3
#define _MM_HINT_T1 2
#define _MM_HINT_T2 1
#define _MM_HINT_NTA 0
#define _mm_prefetch(address, hint) __builtin_prefetch((const void *)(address), 0, (hint))
#define _MM_SHUFFLE(z, y, x, w) (((z) << 6) | ((y) << 4) | ((x) << 2) | (w))

H2_SSE __m128 h2_m128(h2_v4sf v) { __m128 r; r.v = v; return r; }
H2_SSE __m128 _mm_setzero_ps(void) { __m128 r; r.v = (h2_v4sf){0, 0, 0, 0}; return r; }
H2_SSE __m128 _mm_set_ss(float a) { __m128 r; r.v = (h2_v4sf){a, 0, 0, 0}; return r; }
H2_SSE __m128 _mm_set1_ps(float a) { __m128 r; r.v = (h2_v4sf){a, a, a, a}; return r; }
H2_SSE __m128 _mm_set_ps(float d, float c, float b, float a) { __m128 r; r.v = (h2_v4sf){a, b, c, d}; return r; }
H2_SSE __m128 _mm_setr_ps(float a, float b, float c, float d) { __m128 r; r.v = (h2_v4sf){a, b, c, d}; return r; }
H2_SSE __m128 _mm_load_ss(const float *p) { return _mm_set_ss(*p); }
H2_SSE __m128 _mm_load_ps(const float *p) { __m128 r; __builtin_memcpy(&r, p, 16); return r; }
H2_SSE __m128 _mm_loadu_ps(const float *p) { __m128 r; __builtin_memcpy(&r, p, 16); return r; }
H2_SSE void _mm_store_ss(float *p, __m128 a) { *p = a.m128_f32[0]; }
H2_SSE void _mm_store_ps(float *p, __m128 a) { __builtin_memcpy(p, &a, 16); }
H2_SSE void _mm_storeu_ps(float *p, __m128 a) { __builtin_memcpy(p, &a, 16); }
H2_SSE __m128 _mm_add_ps(__m128 a, __m128 b) { return h2_m128(a.v + b.v); }
H2_SSE __m128 _mm_sub_ps(__m128 a, __m128 b) { return h2_m128(a.v - b.v); }
H2_SSE __m128 _mm_mul_ps(__m128 a, __m128 b) { return h2_m128(a.v * b.v); }
H2_SSE __m128 _mm_div_ps(__m128 a, __m128 b) { return h2_m128(a.v / b.v); }
H2_SSE __m128 _mm_add_ss(__m128 a, __m128 b) { a.m128_f32[0] += b.m128_f32[0]; return a; }
H2_SSE __m128 _mm_sub_ss(__m128 a, __m128 b) { a.m128_f32[0] -= b.m128_f32[0]; return a; }
H2_SSE __m128 _mm_mul_ss(__m128 a, __m128 b) { a.m128_f32[0] *= b.m128_f32[0]; return a; }
H2_SSE __m128 _mm_div_ss(__m128 a, __m128 b) { a.m128_f32[0] /= b.m128_f32[0]; return a; }
H2_SSE __m128 _mm_sqrt_ss(__m128 a) { a.m128_f32[0] = sqrtf(a.m128_f32[0]); return a; }
H2_SSE __m128 _mm_rsqrt_ss(__m128 a) { a.m128_f32[0] = 1.0f / sqrtf(a.m128_f32[0]); return a; }
H2_SSE __m128 _mm_rcp_ss(__m128 a) { a.m128_f32[0] = 1.0f / a.m128_f32[0]; return a; }
H2_SSE __m128 _mm_min_ps(__m128 a, __m128 b) { int i; for (i = 0; i < 4; i++) a.m128_f32[i] = a.m128_f32[i] < b.m128_f32[i] ? a.m128_f32[i] : b.m128_f32[i]; return a; }
H2_SSE __m128 _mm_max_ps(__m128 a, __m128 b) { int i; for (i = 0; i < 4; i++) a.m128_f32[i] = a.m128_f32[i] > b.m128_f32[i] ? a.m128_f32[i] : b.m128_f32[i]; return a; }
H2_SSE __m128 _mm_and_ps(__m128 a, __m128 b) { int i; for (i = 0; i < 4; i++) a.m128_u32[i] &= b.m128_u32[i]; return a; }
H2_SSE __m128 _mm_or_ps(__m128 a, __m128 b) { int i; for (i = 0; i < 4; i++) a.m128_u32[i] |= b.m128_u32[i]; return a; }
H2_SSE __m128 _mm_xor_ps(__m128 a, __m128 b) { int i; for (i = 0; i < 4; i++) a.m128_u32[i] ^= b.m128_u32[i]; return a; }
H2_SSE __m128 _mm_andnot_ps(__m128 a, __m128 b) { int i; for (i = 0; i < 4; i++) a.m128_u32[i] = ~a.m128_u32[i] & b.m128_u32[i]; return a; }
H2_SSE __m128 _mm_shuffle_ps(__m128 a, __m128 b, unsigned int imm)
{
	__m128 r;
	r.m128_f32[0] = a.m128_f32[imm & 3];
	r.m128_f32[1] = a.m128_f32[(imm >> 2) & 3];
	r.m128_f32[2] = b.m128_f32[(imm >> 4) & 3];
	r.m128_f32[3] = b.m128_f32[(imm >> 6) & 3];
	return r;
}
H2_SSE int _mm_cvtt_ss2si(__m128 a) { return (int)a.m128_f32[0]; }
H2_SSE int _mm_cvttss_si32(__m128 a) { return (int)a.m128_f32[0]; }
H2_SSE float _mm_cvtss_f32(__m128 a) { return a.m128_f32[0]; }
H2_SSE __m64 _mm_setzero_si64(void) { __m64 r; r.m64_u64 = 0; return r; }
H2_SSE void _mm_empty(void) {}

#define _mm_getcsr h2_mm_getcsr
#define _mm_setcsr h2_mm_setcsr
/* MXCSR: the real register on x86; elsewhere a remembered value (the
   sources save/restore it around code that wants flush-to-zero) */
#if defined(__i386__) || defined(__x86_64__)
H2_SSE unsigned int _mm_getcsr(void) { return __builtin_ia32_stmxcsr(); }
H2_SSE void _mm_setcsr(unsigned int value) { __builtin_ia32_ldmxcsr(value); }
#else
#ifdef __cplusplus
extern "C" {
#endif
extern unsigned int h2_emulated_mxcsr;
#ifdef __cplusplus
}
#endif
H2_SSE unsigned int _mm_getcsr(void) { return h2_emulated_mxcsr; }
H2_SSE void _mm_setcsr(unsigned int value) { h2_emulated_mxcsr = value; }
#endif

#endif
