#include "middleware/foc_math.h"

#include <stddef.h>

/* 256-entry full-period sine lookup table (sin(2*pi*i/256), i=0..255). */
static const float g_sin_lut[256] = {
    0.0000000f,  0.0245412f,  0.0490677f,  0.0735646f,  0.0980171f,
    0.1224107f,  0.1467305f,  0.1709619f,  0.1950903f,  0.2191012f,
    0.2429802f,  0.2667128f,  0.2902847f,  0.3136817f,  0.3368899f,
    0.3598950f,  0.3826834f,  0.4052413f,  0.4275551f,  0.4496113f,
    0.4713967f,  0.4928982f,  0.5141027f,  0.5349976f,  0.5555702f,
    0.5758082f,  0.5956993f,  0.6152316f,  0.6343933f,  0.6531728f,
    0.6715590f,  0.6895405f,  0.7071068f,  0.7242471f,  0.7409511f,
    0.7572088f,  0.7730105f,  0.7883464f,  0.8032075f,  0.8175848f,
    0.8314696f,  0.8448536f,  0.8577286f,  0.8700870f,  0.8819213f,
    0.8932243f,  0.9039893f,  0.9142098f,  0.9238795f,  0.9329928f,
    0.9415441f,  0.9495282f,  0.9569403f,  0.9637761f,  0.9700313f,
    0.9757021f,  0.9807853f,  0.9852776f,  0.9891765f,  0.9924795f,
    0.9951847f,  0.9972905f,  0.9987955f,  0.9996988f,  1.0000000f,
    0.9996988f,  0.9987955f,  0.9972905f,  0.9951847f,  0.9924795f,
    0.9891765f,  0.9852776f,  0.9807853f,  0.9757021f,  0.9700313f,
    0.9637761f,  0.9569403f,  0.9495282f,  0.9415441f,  0.9329928f,
    0.9238795f,  0.9142098f,  0.9039893f,  0.8932243f,  0.8819213f,
    0.8700870f,  0.8577286f,  0.8448536f,  0.8314696f,  0.8175848f,
    0.8032075f,  0.7883464f,  0.7730105f,  0.7572088f,  0.7409511f,
    0.7242471f,  0.7071068f,  0.6895405f,  0.6715590f,  0.6531728f,
    0.6343933f,  0.6152316f,  0.5956993f,  0.5758082f,  0.5555702f,
    0.5349976f,  0.5141027f,  0.4928982f,  0.4713967f,  0.4496113f,
    0.4275551f,  0.4052413f,  0.3826834f,  0.3598950f,  0.3368899f,
    0.3136817f,  0.2902847f,  0.2667128f,  0.2429802f,  0.2191012f,
    0.1950903f,  0.1709619f,  0.1467305f,  0.1224107f,  0.0980171f,
    0.0735646f,  0.0490677f,  0.0245412f,  0.0000000f,  -0.0245412f,
    -0.0490677f, -0.0735646f, -0.0980171f, -0.1224107f, -0.1467305f,
    -0.1709619f, -0.1950903f, -0.2191012f, -0.2429802f, -0.2667128f,
    -0.2902847f, -0.3136817f, -0.3368899f, -0.3598950f, -0.3826834f,
    -0.4052413f, -0.4275551f, -0.4496113f, -0.4713967f, -0.4928982f,
    -0.5141027f, -0.5349976f, -0.5555702f, -0.5758082f, -0.5956993f,
    -0.6152316f, -0.6343933f, -0.6531728f, -0.6715590f, -0.6895405f,
    -0.7071068f, -0.7242471f, -0.7409511f, -0.7572088f, -0.7730105f,
    -0.7883464f, -0.8032075f, -0.8175848f, -0.8314696f, -0.8448536f,
    -0.8577286f, -0.8700870f, -0.8819213f, -0.8932243f, -0.9039893f,
    -0.9142098f, -0.9238795f, -0.9329928f, -0.9415441f, -0.9495282f,
    -0.9569403f, -0.9637761f, -0.9700313f, -0.9757021f, -0.9807853f,
    -0.9852776f, -0.9891765f, -0.9924795f, -0.9951847f, -0.9972905f,
    -0.9987955f, -0.9996988f, -1.0000000f, -0.9996988f, -0.9987955f,
    -0.9972905f, -0.9951847f, -0.9924795f, -0.9891765f, -0.9852776f,
    -0.9807853f, -0.9757021f, -0.9700313f, -0.9637761f, -0.9569403f,
    -0.9495282f, -0.9415441f, -0.9329928f, -0.9238795f, -0.9142098f,
    -0.9039893f, -0.8932243f, -0.8819213f, -0.8700870f, -0.8577286f,
    -0.8448536f, -0.8314696f, -0.8175848f, -0.8032075f, -0.7883464f,
    -0.7730105f, -0.7572088f, -0.7409511f, -0.7242471f, -0.7071068f,
    -0.6895405f, -0.6715590f, -0.6531728f, -0.6343933f, -0.6152316f,
    -0.5956993f, -0.5758082f, -0.5555702f, -0.5349976f, -0.5141027f,
    -0.4928982f, -0.4713967f, -0.4496113f, -0.4275551f, -0.4052413f,
    -0.3826834f, -0.3598950f, -0.3368899f, -0.3136817f, -0.2902847f,
    -0.2667128f, -0.2429802f, -0.2191012f, -0.1950903f, -0.1709619f,
    -0.1467305f, -0.1224107f, -0.0980171f, -0.0735646f, -0.0490677f,
    -0.0245412f,
};

float foc_clampf(float val, float lo, float hi)
{
    float result = val;

    if (result < lo)
    {
        result = lo;
    }
    else if (result > hi)
    {
        result = hi;
    }
    else
    {
        /* Value is within [lo, hi]. */
    }

    return result;
}

float foc_wrap_2pi(float angle_rad)
{
    float turns = angle_rad * (1.0f / FOC_TWO_PI);
    int32_t whole = (int32_t)turns;
    float wrapped = angle_rad - ((float)whole * FOC_TWO_PI);

    if (wrapped < 0.0f)
    {
        wrapped += FOC_TWO_PI;
    }
    if (wrapped >= FOC_TWO_PI)
    {
        wrapped -= FOC_TWO_PI;
    }

    return wrapped;
}

float foc_wrap_pi(float angle_rad)
{
    float wrapped = foc_wrap_2pi(angle_rad + FOC_PI) - FOC_PI;
    return wrapped;
}

void foc_sincos(float angle_rad, float *out_sin, float *out_cos)
{
    float wrapped = foc_wrap_2pi(angle_rad);
    float pos = wrapped * (256.0f / FOC_TWO_PI);
    uint32_t idx = (uint32_t)pos & 255u;
    uint32_t next = (idx + 1u) & 255u;
    float frac = pos - (float)(uint32_t)pos;

    if (out_sin != NULL)
    {
        *out_sin = g_sin_lut[idx] + (frac * (g_sin_lut[next] - g_sin_lut[idx]));
    }

    if (out_cos != NULL)
    {
        uint32_t cidx = (idx + 64u) & 255u;
        uint32_t cnext = (cidx + 1u) & 255u;
        *out_cos =
            g_sin_lut[cidx] + (frac * (g_sin_lut[cnext] - g_sin_lut[cidx]));
    }
}

void foc_clarke(float ia, float ib, float ic, float *out_alpha, float *out_beta)
{
    if (out_alpha != NULL)
    {
        *out_alpha = FOC_ONE_THIRD * ((2.0f * ia) - ib - ic);
    }

    if (out_beta != NULL)
    {
        *out_beta = FOC_INV_SQRT3 * (ib - ic);
    }
}

void foc_park(float alpha, float beta, float sin_t, float cos_t, float *out_d,
              float *out_q)
{
    if (out_d != NULL)
    {
        *out_d = (alpha * cos_t) + (beta * sin_t);
    }

    if (out_q != NULL)
    {
        *out_q = (-alpha * sin_t) + (beta * cos_t);
    }
}

void foc_inv_park(float vd, float vq, float sin_t, float cos_t,
                  float *out_alpha, float *out_beta)
{
    if (out_alpha != NULL)
    {
        *out_alpha = (vd * cos_t) - (vq * sin_t);
    }

    if (out_beta != NULL)
    {
        *out_beta = (vd * sin_t) + (vq * cos_t);
    }
}

void foc_svpwm(float v_alpha, float v_beta, float v_bus, float min_duty,
               float max_duty, float *out_da, float *out_db, float *out_dc)
{
    float da = 0.5f;
    float db = 0.5f;
    float dc = 0.5f;

    if (v_bus >= 1.0f)
    {
        float inv_vbus = 1.0f / v_bus;
        float va = v_alpha;
        float vb = (-0.5f * v_alpha) + (FOC_SQRT3_OVER_2 * v_beta);
        float vc = (-0.5f * v_alpha) - (FOC_SQRT3_OVER_2 * v_beta);

        float v_min = va;
        if (vb < v_min)
        {
            v_min = vb;
        }
        if (vc < v_min)
        {
            v_min = vc;
        }

        float v_max = va;
        if (vb > v_max)
        {
            v_max = vb;
        }
        if (vc > v_max)
        {
            v_max = vc;
        }

        float v_mid = 0.5f * (v_min + v_max);
        da = foc_clampf(0.5f + ((va - v_mid) * inv_vbus), min_duty, max_duty);
        db = foc_clampf(0.5f + ((vb - v_mid) * inv_vbus), min_duty, max_duty);
        dc = foc_clampf(0.5f + ((vc - v_mid) * inv_vbus), min_duty, max_duty);
    }

    if (out_da != NULL)
    {
        *out_da = da;
    }
    if (out_db != NULL)
    {
        *out_db = db;
    }
    if (out_dc != NULL)
    {
        *out_dc = dc;
    }
}

void foc_reconstruct_currents(float ia_raw, float ib_raw, float ic_raw,
                              float da, float db, float dc,
                              float max_sample_duty, float *out_ia,
                              float *out_ib, float *out_ic)
{
    float ia = ia_raw;
    float ib = ib_raw;
    float ic = ic_raw;

    if ((da >= db) && (da >= dc))
    {
        if (da > max_sample_duty)
        {
            ia = -ib - ic;
        }
    }
    else if ((db >= da) && (db >= dc))
    {
        if (db > max_sample_duty)
        {
            ib = -ia - ic;
        }
    }
    else
    {
        if (dc > max_sample_duty)
        {
            ic = -ia - ib;
        }
    }

    if (out_ia != NULL)
    {
        *out_ia = ia;
    }
    if (out_ib != NULL)
    {
        *out_ib = ib;
    }
    if (out_ic != NULL)
    {
        *out_ic = ic;
    }
}
