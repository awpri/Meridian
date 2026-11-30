// metal_lint prelude — a STAND-IN for <metal_stdlib> so clang (C++17,
// -fsyntax-only) can type-check the exact Metal source AE compiles at
// GPU_DEVICE_SETUP, on machines without Apple's Metal compiler (the Linux
// verification rig). It is NOT Metal: it models what bites in practice —
// C++ (not C99/OpenCL) semantics, Metal's overload sets (mixed-type
// min/max/clamp are ambiguous), no OpenCL-only builtins (mad, native_*,
// convert_*, (float4)(...) literals), no double. The real compile still
// happens on the Mac (metal smokes / in-host); this catches most breakage
// early. tools/metal_lint/metal_lint.py rewrites vector constructor calls
// T(a, b, ...) -> __mrd_mk_T(a, b, ...) before compiling.
#pragma once
#define kernel
#define device
#define constant const
#define thread
#define threadgroup

namespace metal {

typedef _Float16 half;
typedef unsigned int uint;
typedef unsigned short ushort;
typedef unsigned char uchar;

#define MRD_VEC(T)                                              \
    typedef T T##2 __attribute__((ext_vector_type(2)));        \
    typedef T T##3 __attribute__((ext_vector_type(3)));        \
    typedef T T##4 __attribute__((ext_vector_type(4)));
MRD_VEC(float)
MRD_VEC(half)
MRD_VEC(int)
MRD_VEC(uint)
MRD_VEC(short)
MRD_VEC(ushort)
typedef bool bool2 __attribute__((ext_vector_type(2)));
typedef bool bool3 __attribute__((ext_vector_type(3)));
typedef bool bool4 __attribute__((ext_vector_type(4)));

enum class access { sample, read, write, read_write };
template <class T, access A = access::sample> struct texture2d {};
template <class T, access A = access::sample> struct texture3d {};
enum class mem_flags : int { mem_none = 0, mem_device = 1, mem_threadgroup = 2, mem_texture = 4 };
void threadgroup_barrier(mem_flags);

// ---- constructors (rewritten calls) ------------------------------------
#define MRD_MK(T)                                                            \
    T##2 __mrd_mk_##T##2(T);                                                 \
    T##2 __mrd_mk_##T##2(T, T);                                              \
    T##3 __mrd_mk_##T##3(T);                                                 \
    T##3 __mrd_mk_##T##3(T, T, T);                                           \
    T##3 __mrd_mk_##T##3(T##2, T);                                           \
    T##3 __mrd_mk_##T##3(T, T##2);                                           \
    T##4 __mrd_mk_##T##4(T);                                                 \
    T##4 __mrd_mk_##T##4(T, T, T, T);                                        \
    T##4 __mrd_mk_##T##4(T##3, T);                                           \
    T##4 __mrd_mk_##T##4(T, T##3);                                           \
    T##4 __mrd_mk_##T##4(T##2, T##2);                                        \
    T##4 __mrd_mk_##T##4(T##2, T, T);
MRD_MK(float)
MRD_MK(half)
MRD_MK(int)
MRD_MK(uint)
// Element-type conversions Metal allows via constructors.
float2 __mrd_mk_float2(half2);
float4 __mrd_mk_float4(half4);
float2 __mrd_mk_float2(int2);
float2 __mrd_mk_float2(uint2);
float4 __mrd_mk_float4(int4);
half2 __mrd_mk_half2(float2);
half4 __mrd_mk_half4(float4);
int2 __mrd_mk_int2(float2);
int2 __mrd_mk_int2(uint2);
uint2 __mrd_mk_uint2(int2);

// ---- math ---------------------------------------------------------------
#define MRD_F1(name)                                                         \
    float name(float); float2 name(float2); float3 name(float3);            \
    float4 name(float4); half name(half); half4 name(half4);
#define MRD_F2(name)                                                         \
    float name(float, float); float2 name(float2, float2);                  \
    float3 name(float3, float3); float4 name(float4, float4);               \
    half name(half, half);
MRD_F1(floor) MRD_F1(ceil) MRD_F1(fract) MRD_F1(fabs) MRD_F1(sqrt) MRD_F1(rsqrt)
MRD_F1(sin) MRD_F1(cos) MRD_F1(tan) MRD_F1(asin) MRD_F1(acos) MRD_F1(atan)
MRD_F1(exp) MRD_F1(exp2) MRD_F1(log) MRD_F1(log2) MRD_F1(log10) MRD_F1(round)
MRD_F1(trunc) MRD_F1(rint) MRD_F1(sign) MRD_F1(saturate) MRD_F1(sinh) MRD_F1(cosh)
MRD_F1(tanh) MRD_F1(abs)
MRD_F2(atan2) MRD_F2(pow) MRD_F2(powr) MRD_F2(fmod) MRD_F2(fmin) MRD_F2(fmax)
MRD_F2(min) MRD_F2(max) MRD_F2(step) MRD_F2(copysign)
float fma(float, float, float);
float4 min(float4, float);
float4 max(float4, float);
int min(int, int); int max(int, int); uint min(uint, uint); uint max(uint, uint);
int2 min(int2, int2); int2 max(int2, int2);
int abs(int);
float clamp(float, float, float); float2 clamp(float2, float2, float2);
float3 clamp(float3, float3, float3); float4 clamp(float4, float4, float4);
float2 clamp(float2, float, float); float3 clamp(float3, float, float);
float4 clamp(float4, float, float);
int clamp(int, int, int); uint clamp(uint, uint, uint);
float mix(float, float, float); float2 mix(float2, float2, float);
float3 mix(float3, float3, float); float4 mix(float4, float4, float);
float2 mix(float2, float2, float2); float3 mix(float3, float3, float3);
float4 mix(float4, float4, float4);
float smoothstep(float, float, float); float4 smoothstep(float4, float4, float4);
float dot(float2, float2); float dot(float3, float3); float dot(float4, float4);
float length(float2); float length(float3); float length(float4);
float distance(float2, float2); float distance(float3, float3);
float2 normalize(float2); float3 normalize(float3); float4 normalize(float4);
float3 cross(float3, float3);
bool isnan(float); bool isinf(float); bool isfinite(float);
float select(float, float, bool); int select(int, int, bool);
template <class T, class U> T as_type(U);

}  // namespace metal
