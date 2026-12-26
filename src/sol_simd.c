#include "sol_internal.h"

#if !defined(SOL_FREESTANDING) && !defined(SOL_NO_SIMD)
    #if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
        #define SOL__ARCH_X86 1
        #if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && (_M_IX86_FP >= 2))
            #define SOL__HAS_SSE2 1
            #include <emmintrin.h>
        #endif
        #if defined(__x86_64__) || defined(_M_X64)
            #if defined(__clang__) || defined(_MSC_VER) || !defined(__MINGW32__) ||                \
                defined(__AVX2__)
                #define SOL__HAS_AVX2 1
                #include <immintrin.h>
            #endif
        #endif
        #if defined(_MSC_VER)
            #include <intrin.h>
        #elif defined(__GNUC__) || defined(__clang__)
            #include <cpuid.h>
        #endif
    #elif defined(__aarch64__) || defined(_M_ARM64)
        #define SOL__HAS_NEON 1
        #include <arm_neon.h>
    #endif
#endif

#if defined(SOL__HAS_AVX2) && (defined(__GNUC__) || defined(__clang__)) && !defined(__AVX2__)
    #define SOL__TARGET_AVX2 __attribute__((target("avx2")))
#else
    #define SOL__TARGET_AVX2
#endif

static bool g_sol_simd_enabled = true;
static uint32_t g_sol_cpu_cached = 0u;
static bool g_sol_cpu_probed = false;

SOL_PRIVATE uint32_t sol__probe_cpu_features(void) {
    uint32_t flags = 0u;

#if defined(SOL__ARCH_X86)
    unsigned int eax = 0u;
    unsigned int ebx = 0u;
    unsigned int ecx = 0u;
    unsigned int edx = 0u;
    unsigned int max_leaf = 0u;

    #if defined(_MSC_VER)
    {
        int info[4];
        __cpuid(info, 0);
        max_leaf = (unsigned int)info[0];
        if (max_leaf >= 1u) {
            __cpuid(info, 1);
            eax = (unsigned int)info[0];
            ebx = (unsigned int)info[1];
            ecx = (unsigned int)info[2];
            edx = (unsigned int)info[3];
        }
    }
    #elif defined(__GNUC__) || defined(__clang__)
    max_leaf = __get_cpuid_max(0u, NULL);
    if (max_leaf >= 1u) {
        __cpuid(1u, eax, ebx, ecx, edx);
    }
    #endif
    (void)eax;
    (void)ebx;
    (void)ecx;

    if ((edx & (1u << 26)) != 0u) {
        flags |= SOL_CPU_SSE2;
    }

    #if defined(SOL__HAS_AVX2)
    /* Verify OSXSAVE (bit 27) and AVX (bit 28), then XCR0 XMM+YMM state (0x6), then Leaf 7 AVX2 */
    if ((ecx & (1u << 27)) != 0u && (ecx & (1u << 28)) != 0u && max_leaf >= 7u) {
        uint32_t xcr0 = 0u;
        #if defined(_MSC_VER)
        xcr0 = (uint32_t)_xgetbv(0);
        #else
        {
            unsigned int xa = 0u;
            unsigned int xd = 0u;
            __asm__ volatile("xgetbv" : "=a"(xa), "=d"(xd) : "c"(0u));
            (void)xd;
            xcr0 = (uint32_t)xa;
        }
        #endif
        if ((xcr0 & 0x6u) == 0x6u) {
            uint32_t l7_ebx = 0u;
        #if defined(_MSC_VER)
            int info7[4];
            __cpuidex(info7, 7, 0);
            l7_ebx = (uint32_t)info7[1];
        #else
            unsigned int l7_eax = 0u;
            unsigned int l7_ecx = 0u;
            unsigned int l7_edx = 0u;
            __cpuid_count(7u, 0u, l7_eax, l7_ebx, l7_ecx, l7_edx);
            (void)l7_eax;
            (void)l7_ecx;
            (void)l7_edx;
        #endif
            if ((l7_ebx & (1u << 5)) != 0u) {
                flags |= SOL_CPU_AVX2;
            }
        }
    }
    #endif
#elif defined(SOL__HAS_NEON)
    flags |= SOL_CPU_NEON;
#endif

    return flags;
}

uint32_t sol_cpu_features(void) {
    if (!g_sol_cpu_probed) {
        g_sol_cpu_cached = sol__probe_cpu_features();
        g_sol_cpu_probed = true;
    }
    return g_sol_cpu_cached;
}

const char *sol_simd_backend_name(void) {
    uint32_t f;
    if (!g_sol_simd_enabled) {
        return "Scalar (C99)";
    }
    f = sol_cpu_features();
#if defined(SOL__HAS_AVX2)
    if ((f & SOL_CPU_AVX2) != 0u) {
        return "AVX2 (256-bit)";
    }
#endif
#if defined(SOL__HAS_SSE2)
    if ((f & SOL_CPU_SSE2) != 0u) {
        return "SSE2 (128-bit)";
    }
#endif
#if defined(SOL__HAS_NEON)
    if ((f & SOL_CPU_NEON) != 0u) {
        return "ARM64 NEON (128-bit)";
    }
#endif
    (void)f;
    return "Scalar (C99)";
}

void sol_simd_set_enabled(bool enabled) {
    g_sol_simd_enabled = enabled;
}

bool sol_simd_is_enabled(void) {
    return g_sol_simd_enabled;
}

/* ============================================================================
 * Scalar Reference Kernels
 * ============================================================================ */

SOL_PRIVATE void sol__scalar_fill_span(uint32_t *dst, int32_t count, uint32_t color) {
    int32_t i;
    for (i = 0; i < count; ++i) {
        dst[i] = color;
    }
}

SOL_PRIVATE void sol__scalar_blend_span(uint32_t *dst, int32_t count, uint32_t color) {
    uint32_t sa = SOL_COLOR_A(color);
    uint32_t inv_a = 255u - sa;
    uint32_t s_rb = (((uint32_t)SOL_COLOR_R(color) * sa + 128u) << 16) |
                    ((uint32_t)SOL_COLOR_B(color) * sa + 128u);
    uint32_t s_ag = (128u << 16) | ((uint32_t)SOL_COLOR_G(color) * sa + 128u);
    int32_t i;

    for (i = 0; i < count; ++i) {
        uint32_t d = dst[i];
        uint32_t rb_sum = (d & 0x00FF00FFu) * inv_a + s_rb;
        uint32_t ag_sum = ((d >> 8) & 0x00FF00FFu) * inv_a + s_ag;
        uint32_t rb = ((rb_sum + ((rb_sum >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
        uint32_t ag = (ag_sum + ((ag_sum >> 8) & 0x00FF00FFu)) & 0xFF00FF00u;
        dst[i] = (ag + (sa << 24)) | rb;
    }
}

SOL_PRIVATE void sol__scalar_blit_over(uint32_t *dst, const uint32_t *src, int32_t count) {
    int32_t i;
    for (i = 0; i < count; ++i) {
        dst[i] = sol__blend_argb_fast(dst[i], src[i]);
    }
}

/* ============================================================================
 * x86_64 SSE2 Kernels
 * ============================================================================ */
#if defined(SOL__HAS_SSE2)

SOL_PRIVATE void sol__sse2_fill_span(uint32_t *dst, int32_t count, uint32_t color) {
    int32_t i = 0;
    __m128i v = _mm_set1_epi32((int)color);
    for (; i + 4 <= count; i += 4) {
        _mm_storeu_si128((__m128i *)(dst + i), v);
    }
    for (; i < count; ++i) {
        dst[i] = color;
    }
}

SOL_PRIVATE __m128i sol__sse2_div255_u16(__m128i x) {
    __m128i c128 = _mm_set1_epi16(128);
    __m128i t = _mm_add_epi16(x, c128);
    t = _mm_add_epi16(t, _mm_srli_epi16(t, 8));
    return _mm_srli_epi16(t, 8);
}

SOL_PRIVATE void sol__sse2_blend_span(uint32_t *dst, int32_t count, uint32_t color) {
    uint32_t sa = SOL_COLOR_A(color);
    uint32_t inv_a = 255u - sa;
    uint32_t sr = SOL_COLOR_R(color);
    uint32_t sg = SOL_COLOR_G(color);
    uint32_t sb = SOL_COLOR_B(color);
    __m128i zero = _mm_setzero_si128();
    __m128i v_inv = _mm_set1_epi16((short)inv_a);
    /* Channel order in memory (LE): B, G, R, A -> keep A lane = 0 before div255, add sa after */
    __m128i v_s_mul = _mm_set_epi16(0, (short)(sr * sa), (short)(sg * sa), (short)(sb * sa), 0,
                                    (short)(sr * sa), (short)(sg * sa), (short)(sb * sa));
    __m128i v_sa_add = _mm_set_epi16((short)sa, 0, 0, 0, (short)sa, 0, 0, 0);
    int32_t i = 0;

    for (; i + 4 <= count; i += 4) {
        __m128i d8 = _mm_loadu_si128((const __m128i *)(dst + i));
        __m128i d_lo = _mm_unpacklo_epi8(d8, zero);
        __m128i d_hi = _mm_unpackhi_epi8(d8, zero);

        __m128i out_lo = _mm_add_epi16(
            sol__sse2_div255_u16(_mm_add_epi16(_mm_mullo_epi16(d_lo, v_inv), v_s_mul)), v_sa_add);
        __m128i out_hi = _mm_add_epi16(
            sol__sse2_div255_u16(_mm_add_epi16(_mm_mullo_epi16(d_hi, v_inv), v_s_mul)), v_sa_add);

        _mm_storeu_si128((__m128i *)(dst + i), _mm_packus_epi16(out_lo, out_hi));
    }
    if (i < count) {
        sol__scalar_blend_span(dst + i, count - i, color);
    }
}

SOL_PRIVATE void sol__sse2_blit_over(uint32_t *dst, const uint32_t *src, int32_t count) {
    __m128i zero = _mm_setzero_si128();
    __m128i v_255 = _mm_set1_epi16(255);
    __m128i mask_a = _mm_set1_epi32((int)0xFF000000u);
    __m128i mask_a_lo = _mm_set_epi16(-1, 0, 0, 0, -1, 0, 0, 0);
    int32_t i = 0;

    for (; i + 4 <= count; i += 4) {
        __m128i s8 = _mm_loadu_si128((const __m128i *)(src + i));
        __m128i sa_bytes = _mm_and_si128(s8, mask_a);
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(sa_bytes, zero)) == 0xFFFF) {
            continue;
        }
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(sa_bytes, mask_a)) == 0xFFFF) {
            _mm_storeu_si128((__m128i *)(dst + i), s8);
            continue;
        }

        {
            __m128i d8 = _mm_loadu_si128((const __m128i *)(dst + i));
            __m128i s_lo = _mm_unpacklo_epi8(s8, zero);
            __m128i s_hi = _mm_unpackhi_epi8(s8, zero);
            __m128i d_lo = _mm_unpacklo_epi8(d8, zero);
            __m128i d_hi = _mm_unpackhi_epi8(d8, zero);

            __m128i sa_lo = _mm_shufflelo_epi16(_mm_shufflehi_epi16(s_lo, _MM_SHUFFLE(3, 3, 3, 3)),
                                                _MM_SHUFFLE(3, 3, 3, 3));
            __m128i sa_hi = _mm_shufflelo_epi16(_mm_shufflehi_epi16(s_hi, _MM_SHUFFLE(3, 3, 3, 3)),
                                                _MM_SHUFFLE(3, 3, 3, 3));

            __m128i inv_lo = _mm_sub_epi16(v_255, sa_lo);
            __m128i inv_hi = _mm_sub_epi16(v_255, sa_hi);

            __m128i s_rgb_lo = _mm_andnot_si128(mask_a_lo, s_lo);
            __m128i s_rgb_hi = _mm_andnot_si128(mask_a_lo, s_hi);

            __m128i out_lo =
                _mm_add_epi16(sol__sse2_div255_u16(_mm_add_epi16(_mm_mullo_epi16(s_rgb_lo, sa_lo),
                                                                 _mm_mullo_epi16(d_lo, inv_lo))),
                              _mm_and_si128(sa_lo, mask_a_lo));
            __m128i out_hi =
                _mm_add_epi16(sol__sse2_div255_u16(_mm_add_epi16(_mm_mullo_epi16(s_rgb_hi, sa_hi),
                                                                 _mm_mullo_epi16(d_hi, inv_hi))),
                              _mm_and_si128(sa_hi, mask_a_lo));

            _mm_storeu_si128((__m128i *)(dst + i), _mm_packus_epi16(out_lo, out_hi));
        }
    }
    if (i < count) {
        sol__scalar_blit_over(dst + i, src + i, count - i);
    }
}

#endif /* SOL__HAS_SSE2 */

/* ============================================================================
 * x86_64 AVX2 Kernels (256-bit: 8 pixels per instruction)
 * ============================================================================ */
#if defined(SOL__HAS_AVX2)

SOL_PRIVATE SOL__TARGET_AVX2 void sol__avx2_fill_span(uint32_t *dst, int32_t count,
                                                      uint32_t color) {
    int32_t i = 0;
    __m256i v = _mm256_set1_epi32((int)color);
    for (; i + 8 <= count; i += 8) {
        _mm256_storeu_si256((__m256i *)(dst + i), v);
    }
    if (i < count) {
        sol__sse2_fill_span(dst + i, count - i, color);
    }
}

SOL_PRIVATE SOL__TARGET_AVX2 __m256i sol__avx2_div255_u16(__m256i x) {
    __m256i c128 = _mm256_set1_epi16(128);
    __m256i t = _mm256_add_epi16(x, c128);
    t = _mm256_add_epi16(t, _mm256_srli_epi16(t, 8));
    return _mm256_srli_epi16(t, 8);
}

SOL_PRIVATE SOL__TARGET_AVX2 void sol__avx2_blend_span(uint32_t *dst, int32_t count,
                                                       uint32_t color) {
    uint32_t sa = SOL_COLOR_A(color);
    uint32_t inv_a = 255u - sa;
    uint32_t sr = SOL_COLOR_R(color);
    uint32_t sg = SOL_COLOR_G(color);
    uint32_t sb = SOL_COLOR_B(color);
    __m256i zero = _mm256_setzero_si256();
    __m256i v_inv = _mm256_set1_epi16((short)inv_a);
    __m256i v_s_mul = _mm256_set_epi16(0, (short)(sr * sa), (short)(sg * sa), (short)(sb * sa), 0,
                                       (short)(sr * sa), (short)(sg * sa), (short)(sb * sa), 0,
                                       (short)(sr * sa), (short)(sg * sa), (short)(sb * sa), 0,
                                       (short)(sr * sa), (short)(sg * sa), (short)(sb * sa));
    __m256i v_sa_add = _mm256_set_epi16((short)sa, 0, 0, 0, (short)sa, 0, 0, 0, (short)sa, 0, 0, 0,
                                        (short)sa, 0, 0, 0);
    int32_t i = 0;

    for (; i + 8 <= count; i += 8) {
        __m256i d8 = _mm256_loadu_si256((const __m256i *)(dst + i));
        __m256i d_lo = _mm256_unpacklo_epi8(d8, zero);
        __m256i d_hi = _mm256_unpackhi_epi8(d8, zero);

        __m256i out_lo = _mm256_add_epi16(
            sol__avx2_div255_u16(_mm256_add_epi16(_mm256_mullo_epi16(d_lo, v_inv), v_s_mul)),
            v_sa_add);
        __m256i out_hi = _mm256_add_epi16(
            sol__avx2_div255_u16(_mm256_add_epi16(_mm256_mullo_epi16(d_hi, v_inv), v_s_mul)),
            v_sa_add);

        _mm256_storeu_si256((__m256i *)(dst + i), _mm256_packus_epi16(out_lo, out_hi));
    }
    if (i < count) {
        sol__sse2_blend_span(dst + i, count - i, color);
    }
}

SOL_PRIVATE SOL__TARGET_AVX2 void sol__avx2_blit_over(uint32_t *dst, const uint32_t *src,
                                                      int32_t count) {
    __m256i zero = _mm256_setzero_si256();
    __m256i v_255 = _mm256_set1_epi16(255);
    __m256i mask_a = _mm256_set1_epi32((int)0xFF000000u);
    __m256i mask_a_lo = _mm256_set_epi16(-1, 0, 0, 0, -1, 0, 0, 0, -1, 0, 0, 0, -1, 0, 0, 0);
    int32_t i = 0;

    for (; i + 8 <= count; i += 8) {
        __m256i s8 = _mm256_loadu_si256((const __m256i *)(src + i));
        __m256i sa_bytes = _mm256_and_si256(s8, mask_a);
        if ((uint32_t)_mm256_movemask_epi8(_mm256_cmpeq_epi32(sa_bytes, zero)) == 0xFFFFFFFFu) {
            continue;
        }
        if ((uint32_t)_mm256_movemask_epi8(_mm256_cmpeq_epi32(sa_bytes, mask_a)) == 0xFFFFFFFFu) {
            _mm256_storeu_si256((__m256i *)(dst + i), s8);
            continue;
        }

        {
            __m256i d8 = _mm256_loadu_si256((const __m256i *)(dst + i));
            __m256i s_lo = _mm256_unpacklo_epi8(s8, zero);
            __m256i s_hi = _mm256_unpackhi_epi8(s8, zero);
            __m256i d_lo = _mm256_unpacklo_epi8(d8, zero);
            __m256i d_hi = _mm256_unpackhi_epi8(d8, zero);

            __m256i sa_lo = _mm256_shufflelo_epi16(
                _mm256_shufflehi_epi16(s_lo, _MM_SHUFFLE(3, 3, 3, 3)), _MM_SHUFFLE(3, 3, 3, 3));
            __m256i sa_hi = _mm256_shufflelo_epi16(
                _mm256_shufflehi_epi16(s_hi, _MM_SHUFFLE(3, 3, 3, 3)), _MM_SHUFFLE(3, 3, 3, 3));

            __m256i inv_lo = _mm256_sub_epi16(v_255, sa_lo);
            __m256i inv_hi = _mm256_sub_epi16(v_255, sa_hi);

            __m256i s_rgb_lo = _mm256_andnot_si256(mask_a_lo, s_lo);
            __m256i s_rgb_hi = _mm256_andnot_si256(mask_a_lo, s_hi);

            __m256i out_lo = _mm256_add_epi16(
                sol__avx2_div255_u16(_mm256_add_epi16(_mm256_mullo_epi16(s_rgb_lo, sa_lo),
                                                      _mm256_mullo_epi16(d_lo, inv_lo))),
                _mm256_and_si256(sa_lo, mask_a_lo));
            __m256i out_hi = _mm256_add_epi16(
                sol__avx2_div255_u16(_mm256_add_epi16(_mm256_mullo_epi16(s_rgb_hi, sa_hi),
                                                      _mm256_mullo_epi16(d_hi, inv_hi))),
                _mm256_and_si256(sa_hi, mask_a_lo));

            _mm256_storeu_si256((__m256i *)(dst + i), _mm256_packus_epi16(out_lo, out_hi));
        }
    }
    if (i < count) {
        sol__sse2_blit_over(dst + i, src + i, count - i);
    }
}

SOL_PRIVATE SOL__TARGET_AVX2 void sol__avx2_convert_row_32(uint32_t *dst, sol_pixel_format_t fmt,
                                                           const uint32_t *src, int32_t width) {
    int32_t i = 0;
    if (fmt == SOL_FMT_XRGB8888) {
        __m256i alpha = _mm256_set1_epi32((int)0xFF000000u);
        for (; i + 8 <= width; i += 8) {
            __m256i v = _mm256_loadu_si256((const __m256i *)(src + i));
            _mm256_storeu_si256((__m256i *)(dst + i), _mm256_or_si256(v, alpha));
        }
    } else if (fmt == SOL_FMT_RGBA8888) {
        /* 0xAARRGGBB (LE: B,G,R,A) -> 0xRRGGBBAA (LE: A,B,G,R) */
        __m256i shuf = _mm256_set_epi8(14, 13, 12, 15, 10, 9, 8, 11, 6, 5, 4, 7, 2, 1, 0, 3, 14, 13,
                                       12, 15, 10, 9, 8, 11, 6, 5, 4, 7, 2, 1, 0, 3);
        for (; i + 8 <= width; i += 8) {
            __m256i v = _mm256_loadu_si256((const __m256i *)(src + i));
            _mm256_storeu_si256((__m256i *)(dst + i), _mm256_shuffle_epi8(v, shuf));
        }
    } else if (fmt == SOL_FMT_BGRA8888) {
        /* 0xAARRGGBB (LE: B,G,R,A) -> 0xBBGGRRAA (LE: A,R,G,B) */
        __m256i shuf = _mm256_set_epi8(12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3, 12, 13,
                                       14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3);
        for (; i + 8 <= width; i += 8) {
            __m256i v = _mm256_loadu_si256((const __m256i *)(src + i));
            _mm256_storeu_si256((__m256i *)(dst + i), _mm256_shuffle_epi8(v, shuf));
        }
    }
    for (; i < width; ++i) {
        uint32_t c = src[i];
        if (fmt == SOL_FMT_XRGB8888) {
            dst[i] = 0xFF000000u | (c & 0x00FFFFFFu);
        } else if (fmt == SOL_FMT_RGBA8888) {
            dst[i] = ((c & 0x00FFFFFFu) << 8) | ((c >> 24) & 0xFFu);
        } else {
            dst[i] = ((uint32_t)SOL_COLOR_B(c) << 24) | ((uint32_t)SOL_COLOR_G(c) << 16) |
                     ((uint32_t)SOL_COLOR_R(c) << 8) | (uint32_t)SOL_COLOR_A(c);
        }
    }
}

#endif /* SOL__HAS_AVX2 */

/* ============================================================================
 * ARM64 NEON Kernels (128-bit)
 * ============================================================================ */
#if defined(SOL__HAS_NEON)

SOL_PRIVATE void sol__neon_fill_span(uint32_t *dst, int32_t count, uint32_t color) {
    int32_t i = 0;
    uint32x4_t v = vdupq_n_u32(color);
    for (; i + 4 <= count; i += 4) {
        vst1q_u32(dst + i, v);
    }
    for (; i < count; ++i) {
        dst[i] = color;
    }
}

SOL_PRIVATE uint16x8_t sol__neon_div255_u16(uint16x8_t x) {
    uint16x8_t t = vaddq_u16(x, vdupq_n_u16(128u));
    t = vaddq_u16(t, vshrq_n_u16(t, 8));
    return vshrq_n_u16(t, 8);
}

SOL_PRIVATE void sol__neon_blend_span(uint32_t *dst, int32_t count, uint32_t color) {
    uint32_t sa = SOL_COLOR_A(color);
    uint16x8_t v_inv = vdupq_n_u16((uint16_t)(255u - sa));
    uint16_t sr_sa = (uint16_t)((uint32_t)SOL_COLOR_R(color) * sa);
    uint16_t sg_sa = (uint16_t)((uint32_t)SOL_COLOR_G(color) * sa);
    uint16_t sb_sa = (uint16_t)((uint32_t)SOL_COLOR_B(color) * sa);
    uint16_t s_arr[8] = {sb_sa, sg_sa, sr_sa, 0u, sb_sa, sg_sa, sr_sa, 0u};
    uint16_t a_arr[8] = {0u, 0u, 0u, (uint16_t)sa, 0u, 0u, 0u, (uint16_t)sa};
    uint16x8_t v_s_mul = vld1q_u16(s_arr);
    uint16x8_t v_sa_add = vld1q_u16(a_arr);
    int32_t i = 0;

    for (; i + 4 <= count; i += 4) {
        uint8x16_t d8 = vld1q_u8((const uint8_t *)(dst + i));
        uint16x8_t d_lo = vmovl_u8(vget_low_u8(d8));
        uint16x8_t d_hi = vmovl_u8(vget_high_u8(d8));

        uint16x8_t out_lo =
            vaddq_u16(sol__neon_div255_u16(vaddq_u16(vmulq_u16(d_lo, v_inv), v_s_mul)), v_sa_add);
        uint16x8_t out_hi =
            vaddq_u16(sol__neon_div255_u16(vaddq_u16(vmulq_u16(d_hi, v_inv), v_s_mul)), v_sa_add);

        vst1q_u8((uint8_t *)(dst + i), vcombine_u8(vmovn_u16(out_lo), vmovn_u16(out_hi)));
    }
    if (i < count) {
        sol__scalar_blend_span(dst + i, count - i, color);
    }
}

SOL_PRIVATE void sol__neon_blit_over(uint32_t *dst, const uint32_t *src, int32_t count) {
    static const uint8_t k_a_idx[16] = {3, 3, 3, 3, 7, 7, 7, 7, 11, 11, 11, 11, 15, 15, 15, 15};
    static const uint16_t k_a_mask[8] = {0u, 0u, 0u, 0xFFFFu, 0u, 0u, 0u, 0xFFFFu};
    uint8x16_t a_shuf = vld1q_u8(k_a_idx);
    uint16x8_t a_mask = vld1q_u16(k_a_mask);
    uint16x8_t v_255 = vdupq_n_u16(255u);
    int32_t i = 0;

    for (; i + 4 <= count; i += 4) {
        uint8x16_t s8 = vld1q_u8((const uint8_t *)(src + i));
        uint8x16_t d8 = vld1q_u8((const uint8_t *)(dst + i));
        uint8x16_t sa8 = vqtbl1q_u8(s8, a_shuf);

        uint16x8_t s_lo = vmovl_u8(vget_low_u8(s8));
        uint16x8_t s_hi = vmovl_u8(vget_high_u8(s8));
        uint16x8_t d_lo = vmovl_u8(vget_low_u8(d8));
        uint16x8_t d_hi = vmovl_u8(vget_high_u8(d8));
        uint16x8_t sa_lo = vmovl_u8(vget_low_u8(sa8));
        uint16x8_t sa_hi = vmovl_u8(vget_high_u8(sa8));

        uint16x8_t inv_lo = vsubq_u16(v_255, sa_lo);
        uint16x8_t inv_hi = vsubq_u16(v_255, sa_hi);

        uint16x8_t s_rgb_lo = vbicq_u16(s_lo, a_mask);
        uint16x8_t s_rgb_hi = vbicq_u16(s_hi, a_mask);

        uint16x8_t out_lo = vaddq_u16(
            sol__neon_div255_u16(vaddq_u16(vmulq_u16(s_rgb_lo, sa_lo), vmulq_u16(d_lo, inv_lo))),
            vandq_u16(sa_lo, a_mask));
        uint16x8_t out_hi = vaddq_u16(
            sol__neon_div255_u16(vaddq_u16(vmulq_u16(s_rgb_hi, sa_hi), vmulq_u16(d_hi, inv_hi))),
            vandq_u16(sa_hi, a_mask));

        vst1q_u8((uint8_t *)(dst + i), vcombine_u8(vmovn_u16(out_lo), vmovn_u16(out_hi)));
    }
    if (i < count) {
        sol__scalar_blit_over(dst + i, src + i, count - i);
    }
}

#endif /* SOL__HAS_NEON */

/* ============================================================================
 * Public Internal Dispatch Entry Points
 * ============================================================================ */

void sol__simd_fill_span(uint32_t *dst, int32_t count, uint32_t color) {
    if (count <= 0) {
        return;
    }
    if (g_sol_simd_enabled && count >= 4) {
        uint32_t f = sol_cpu_features();
#if defined(SOL__HAS_AVX2)
        if ((f & SOL_CPU_AVX2) != 0u && count >= 8) {
            sol__avx2_fill_span(dst, count, color);
            return;
        }
#endif
#if defined(SOL__HAS_SSE2)
        if ((f & SOL_CPU_SSE2) != 0u) {
            sol__sse2_fill_span(dst, count, color);
            return;
        }
#endif
#if defined(SOL__HAS_NEON)
        if ((f & SOL_CPU_NEON) != 0u) {
            sol__neon_fill_span(dst, count, color);
            return;
        }
#endif
        (void)f;
    }
    sol__scalar_fill_span(dst, count, color);
}

void sol__simd_blend_span(uint32_t *dst, int32_t count, uint32_t color) {
    if (count <= 0) {
        return;
    }
    if (g_sol_simd_enabled && count >= 4) {
        uint32_t f = sol_cpu_features();
#if defined(SOL__HAS_AVX2)
        if ((f & SOL_CPU_AVX2) != 0u && count >= 8) {
            sol__avx2_blend_span(dst, count, color);
            return;
        }
#endif
#if defined(SOL__HAS_SSE2)
        if ((f & SOL_CPU_SSE2) != 0u) {
            sol__sse2_blend_span(dst, count, color);
            return;
        }
#endif
#if defined(SOL__HAS_NEON)
        if ((f & SOL_CPU_NEON) != 0u) {
            sol__neon_blend_span(dst, count, color);
            return;
        }
#endif
        (void)f;
    }
    sol__scalar_blend_span(dst, count, color);
}

void sol__simd_blit_over(uint32_t *dst, const uint32_t *src, int32_t count) {
    if (count <= 0) {
        return;
    }
    if (g_sol_simd_enabled && count >= 4) {
        uint32_t f = sol_cpu_features();
#if defined(SOL__HAS_AVX2)
        if ((f & SOL_CPU_AVX2) != 0u && count >= 8) {
            sol__avx2_blit_over(dst, src, count);
            return;
        }
#endif
#if defined(SOL__HAS_SSE2)
        if ((f & SOL_CPU_SSE2) != 0u) {
            sol__sse2_blit_over(dst, src, count);
            return;
        }
#endif
#if defined(SOL__HAS_NEON)
        if ((f & SOL_CPU_NEON) != 0u) {
            sol__neon_blit_over(dst, src, count);
            return;
        }
#endif
        (void)f;
    }
    sol__scalar_blit_over(dst, src, count);
}

bool sol__simd_convert_row(uint32_t *dst, sol_pixel_format_t dst_fmt, const uint32_t *src_argb,
                           int32_t width) {
    if (!g_sol_simd_enabled || width < 8) {
        return false;
    }
    if (dst_fmt != SOL_FMT_XRGB8888 && dst_fmt != SOL_FMT_RGBA8888 && dst_fmt != SOL_FMT_BGRA8888) {
        return false;
    }
#if defined(SOL__HAS_AVX2)
    if ((sol_cpu_features() & SOL_CPU_AVX2) != 0u) {
        sol__avx2_convert_row_32(dst, dst_fmt, src_argb, width);
        return true;
    }
#else
    (void)dst;
    (void)src_argb;
#endif
    return false;
}
