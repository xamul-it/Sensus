#pragma once
/* the headers of libavutil declare things with these; the H.264 decoder calls none of them. What is missing here is in libavutil/libm.h */
double floor(double); double ceil(double); double sqrt(double); double fabs(double); double exp(double);
double log(double); double pow(double, double); double ldexp(double, int); double frexp(double, int *);
double atan2(double, double); double sin(double); double cos(double);
float sqrtf(float); float powf(float, float); float fabsf(float); long long llrint(double); long long llrintf(float);
#define signbit(x) __builtin_signbit(x)
#define NAN __builtin_nanf("")
#define INFINITY __builtin_inff()
#define M_PI 3.14159265358979323846
#define M_E 2.7182818284590452354
#define M_LN2 0.69314718055994530942
#define M_SQRT1_2 0.70710678118654752440
