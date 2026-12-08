#ifndef TONEMAP_GLSL
#define TONEMAP_GLSL

// GT (Uchimura 2017)
const float GT_MAX_BRIGHTNESS   = 1.0;
const float GT_CONTRAST         = 1.0;
const float GT_LINEAR_START     = 0.22;
const float GT_LINEAR_LENGTH    = 0.4;
const float GT_BLACK_TIGHTNESS  = 1.33;
const float GT_PEDESTAL         = 0.0;

float GTCurve(float x)
{
	float P = GT_MAX_BRIGHTNESS;
	float a = GT_CONTRAST;
	float m = GT_LINEAR_START;
	float l = GT_LINEAR_LENGTH;
	float c = GT_BLACK_TIGHTNESS;
	float b = GT_PEDESTAL;

	float l0 = ((P - m) * l) / a;
	float S0 = m + l0;
	float S1 = m + a * l0;
	float C2 = (a * P) / (P - S1);
	float CP = -C2 / P;

	float w0 = 1.0 - smoothstep(0.0, m, x);
	float w2 = step(m + l0, x);
	float w1 = 1.0 - w0 - w2;

	float T = m * pow(x / m, c) + b;
	float L = m + a * (x - m);
	float S = P - (P - S1) * exp(CP * (x - S0));

	return T * w0 + L * w1 + S * w2;
}

vec3 TonemapGT(vec3 c)
{
	return vec3(GTCurve(c.r), GTCurve(c.g), GTCurve(c.b));
}

#endif
