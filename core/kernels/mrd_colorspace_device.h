/* Shared GPU mirror of the built-in color spaces' transfer functions
** (mrd/colorspace.h, core/src/colorspace.cpp): MrdCsEncode (linear -> code)
** and MrdCsDecode (code -> linear, clamped to +-65504), tf = mrd::CsTransfer. Same statements,
** same float literals as the CPU; change both together. The gamut matrices
** are composed on the host. */
#ifndef MRD_COLORSPACE_DEVICE_H
#define MRD_COLORSPACE_DEVICE_H

GF_DEVICE_FUNCTION float MrdCsLog10(float x) { return log(x) * 0.43429448190325182765f; }
GF_DEVICE_FUNCTION float MrdCsLog2(float x) { return log(x) * 1.44269504088896340736f; }
GF_DEVICE_FUNCTION float MrdCsPow10(float x) { return exp(x * 2.30258509299404568402f); }
GF_DEVICE_FUNCTION float MrdCsExp2(float x) { return exp(x * 0.69314718055994530942f); }
GF_DEVICE_FUNCTION float MrdCsSign(float v, float m) { return v < 0.0f ? -m : m; }

GF_DEVICE_FUNCTION float MrdCsEncode(int tf, float v)
{
    float a = v < 0.0f ? -v : v;
    if (tf == 1)
        return MrdCsSign(v, a <= 0.0031308f ? 12.92f * a : 1.055f * pow(a, 0.41666666666666667f) - 0.055f);
    if (tf == 2) return MrdCsSign(v, pow(a, 0.45454545454545454f));
    if (tf == 3) return MrdCsSign(v, pow(a, 0.41666666666666667f));
    if (tf == 4) return MrdCsSign(v, pow(a, 0.38461538461538462f));
    if (tf == 5)
    {
        float y = pow(a * 0.01f, 0.1593017578125f);
        return MrdCsSign(v, pow((0.8359375f + 18.8515625f * y) / (1.0f + 18.6875f * y), 78.84375f));
    }
    if (tf == 6) return MrdCsSign(v, a < 0.25f ? sqrt(a) : 0.17883277f * log(a - 0.07116723f) + 0.80782559016f);
    if (tf == 7)
        return v <= 0.0078125f ? 10.5402377416545f * v + 0.0729055341958355f : (MrdCsLog2(v) + 9.72f) / 17.52f;
    if (tf == 8)
    {
        if (v <= 0.0f) return -0.3584474886f;
        return v < 3.0517578125e-05f ? (MrdCsLog2(1.52587890625e-05f + v * 0.5f) + 9.72f) / 17.52f
                                     : (MrdCsLog2(v) + 9.72f) / 17.52f;
    }
    if (tf == 9)
        return v > 0.0105909905f ? 0.2471896383f * MrdCsLog10(5.5555555556f * v + 0.052272275f) + 0.3855369987f
                                 : 5.3676547949f * v + 0.092809357f;
    if (tf == 10)
        return v >= -0.0180569961199f
                   ? 0.0647954196341293f * MrdCsLog2(2231.82630906769f * v + 64.0f) - 0.295908392682586f
                   : (v + 0.0180569961199f) / 0.1135972086f;
    if (tf == 11)
        return v >= 0.01125f ? (420.0f + MrdCsLog10((v + 0.01f) / 0.19f) * 261.5f) / 1023.0f
                             : (v * 6774.2484171467f + 95.0f) / 1023.0f;
    if (tf == 12) return v < 0.01f ? 5.6f * v + 0.125f : 0.241514f * MrdCsLog10(v + 0.00873f) + 0.598206f;
    if (tf == 13)
    {
        float x = v + 0.01f;
        return x < 0.0f ? x * 15.1927f : 0.224282f * MrdCsLog10(x * 155.975327f + 1.0f);
    }
    if (tf == 14)
    {
        float x = v / 0.9f;
        if (x < -0.014f) return -0.36726845f * MrdCsLog10(-x * 14.98325f + 1.0f) + 0.12783901f;
        return x <= 0.014f ? 1.9754798f * x + 0.12512219f : 0.36726845f * MrdCsLog10(x * 14.98325f + 1.0f) + 0.12240537f;
    }
    if (tf == 15)
    {
        float x = v / 0.9f;
        return x < 0.0f ? -0.24136077f * MrdCsLog10(-x * 87.099375f + 1.0f) + 0.092864125f
                        : 0.24136077f * MrdCsLog10(x * 87.099375f + 1.0f) + 0.092864125f;
    }
    if (tf == 16)
        return v < 0.00089f ? 8.735631f * v + 0.092864f : 0.344676f * MrdCsLog10(0.555556f * v + 0.009468f) + 0.790453f;
    if (tf == 17)
    {
        if (v >= 0.01f) return 0.08550479f * MrdCsLog2(v + 0.00964052f) + 0.69336945f;
        return v >= -0.05641088f ? 47.28711236f * (v + 0.05641088f) * (v + 0.05641088f) : 0.0f;
    }
    if (tf == 18) return v <= 0.00262409f ? v * 10.44426855f : 0.07329248f * (MrdCsLog2(v + 0.0075f) + 7.0f);
    return v;
}

GF_DEVICE_FUNCTION float MrdCsDecodeCurve(int tf, float v)
{
    float a = v < 0.0f ? -v : v;
    if (tf == 1) return MrdCsSign(v, a <= 0.04045f ? a / 12.92f : pow((a + 0.055f) / 1.055f, 2.4f));
    if (tf == 2) return MrdCsSign(v, pow(a, 2.2f));
    if (tf == 3) return MrdCsSign(v, pow(a, 2.4f));
    if (tf == 4) return MrdCsSign(v, pow(a, 2.6f));
    if (tf == 5)
    {
        float x = pow(a < 1.0f ? a : 1.0f, 0.012683313515656f);
        float n = x - 0.8359375f > 0.0f ? x - 0.8359375f : 0.0f;
        return MrdCsSign(v, pow(n / (18.8515625f - 18.6875f * x), 6.277394636015326f) * 100.0f);
    }
    if (tf == 6) return MrdCsSign(v, a < 0.5f ? a * a : 0.07116723f + exp((a - 0.80782559016f) / 0.17883277f));
    if (tf == 7)
        return v <= 0.155251141552511f ? (v - 0.0729055341958355f) / 10.5402377416545f
                                       : MrdCsExp2(v * 17.52f - 9.72f);
    if (tf == 8)
        return v < -0.301369863f ? (MrdCsExp2(v * 17.52f - 9.72f) - 1.52587890625e-05f) * 2.0f
                                 : MrdCsExp2(v * 17.52f - 9.72f);
    if (tf == 9)
        return v > 0.1496581379f ? (MrdCsPow10((v - 0.3855369987f) / 0.2471896383f) - 0.052272275f) / 5.5555555556f
                                 : (v - 0.092809357f) / 5.3676547949f;
    if (tf == 10)
        return v >= 0.0f ? (MrdCsExp2((v + 0.295908392682586f) / 0.0647954196341293f) - 64.0f) / 2231.82630906769f
                         : v * 0.1135972086f - 0.0180569961199f;
    if (tf == 11)
        return v >= 0.1673609919f ? MrdCsPow10((v * 1023.0f - 420.0f) / 261.5f) * 0.19f - 0.01f
                                  : (v * 1023.0f - 95.0f) / 6774.2484171467f;
    if (tf == 12) return v < 0.181f ? (v - 0.125f) / 5.6f : MrdCsPow10((v - 0.598206f) / 0.241514f) - 0.00873f;
    if (tf == 13) return v < 0.0f ? v / 15.1927f - 0.01f : (MrdCsPow10(v / 0.224282f) - 1.0f) / 155.975327f - 0.01f;
    if (tf == 14)
    {
        float x;
        if (v < 0.097465473f)
            x = -(MrdCsPow10((0.12783901f - v) / 0.36726845f) - 1.0f) / 14.98325f;
        else if (v <= 0.15277891f)
            x = (v - 0.12512219f) / 1.9754798f;
        else
            x = (MrdCsPow10((v - 0.12240537f) / 0.36726845f) - 1.0f) / 14.98325f;
        return x * 0.9f;
    }
    if (tf == 15)
    {
        float x = v < 0.092864125f ? -(MrdCsPow10((0.092864125f - v) / 0.24136077f) - 1.0f) / 87.099375f
                                   : (MrdCsPow10((v - 0.092864125f) / 0.24136077f) - 1.0f) / 87.099375f;
        return x * 0.9f;
    }
    if (tf == 16)
        return v < 0.100537775223865f ? (v - 0.092864f) / 8.735631f
                                      : (MrdCsPow10((v - 0.790453f) / 0.344676f) - 0.009468f) / 0.555556f;
    if (tf == 17)
    {
        if (v >= 0.208555316f) return MrdCsExp2((v - 0.69336945f) / 0.08550479f) - 0.00964052f;
        return v >= 0.0f ? sqrt(v / 47.28711236f) - 0.05641088f : -0.05641088f;
    }
    if (tf == 18) return v <= 0.02740668f ? v / 10.44426855f : MrdCsExp2(v / 0.07329248f - 7.0f) - 0.0075f;
    return v;
}

GF_DEVICE_FUNCTION float MrdCsDecode(int tf, float v)
{
    float x = MrdCsDecodeCurve(tf, v);
    return x < -65504.0f ? -65504.0f : (x > 65504.0f ? 65504.0f : x);
}

#endif  /* MRD_COLORSPACE_DEVICE_H */
