#ifndef NRD_COMMON_GLSL
#define NRD_COMMON_GLSL
 
const vec3  NRD_HIT_DIST_PARAMS         = vec3(3.0, 0.1, 20.0);
const vec3  NRD_DIFFUSE_HIT_DIST_PARAMS = vec3(1.5, 0.1, 20.0);
const float NRD_FP16_MAX = 65504.0;
 
vec4 NRD_PackNormalAndRoughness(vec3 N, float linearRoughness)
{
	N /= max(abs(N.x) + abs(N.y) + abs(N.z), 1e-8);
 
	vec3 r;
	r.y = N.y * 0.5 + 0.5;
	r.x = N.x * 0.5 + r.y;
	r.y -= N.x * 0.5;
 
	float roughness = max(linearRoughness, 1.5 / 512.0);
	r.z = (N.z < 0.0 ? -roughness : roughness) * 0.5 + 0.5;
 
	return vec4(r, 0.0);
}
 
float NRD_GetSpecMagicCurve(float roughness)
{
	float f = 1.0 - exp2(-200.0 * roughness * roughness);
	return f * sqrt(clamp(roughness, 0.0, 1.0));
}
 
float REBLUR_FrontEnd_GetNormHitDist(float hitDist, float viewZ, vec3 hitDistParams, float linearRoughness)
{
	float smc = NRD_GetSpecMagicCurve(linearRoughness);
	float f = (hitDistParams.x + abs(viewZ) * hitDistParams.y)
			* mix(hitDistParams.z, 1.0, smc);

	return clamp(hitDist / f, 0.0, 1.0);
}

float REBLUR_FrontEnd_GetNormHitDist(float hitDist, float viewZ, float linearRoughness)
{
	return REBLUR_FrontEnd_GetNormHitDist(hitDist, viewZ, NRD_HIT_DIST_PARAMS, linearRoughness);
}

float REBLUR_GetHitDist(float normHitDist, float viewZ, vec3 hitDistParams, float linearRoughness)
{
	float smc = NRD_GetSpecMagicCurve(linearRoughness);
	float f = (hitDistParams.x + abs(viewZ) * hitDistParams.y)
			* mix(hitDistParams.z, 1.0, smc);

	return normHitDist * f;
}

float REBLUR_GetHitDist(float normHitDist, float viewZ, float linearRoughness)
{
	return REBLUR_GetHitDist(normHitDist, viewZ, NRD_HIT_DIST_PARAMS, linearRoughness);
}
 
vec3 NRD_LinearToYCoCg(vec3 color)
{
	return vec3(
		dot(color, vec3( 0.25, 0.5,  0.25)),
		dot(color, vec3( 0.5,  0.0, -0.5 )),
		dot(color, vec3(-0.25, 0.5, -0.25)));
}
 
vec3 NRD_YCoCgToLinear(vec3 color)
{
	float t = color.x - color.z;
 
	vec3 r;
	r.y = color.x + color.z;
	r.x = t + color.y;
	r.z = t - color.y;
 
	return max(r, vec3(0.0));
}
 
vec4 REBLUR_FrontEnd_PackRadianceAndNormHitDist(vec3 radiance, float normHitDist)
{
	bool bad = any(isnan(radiance)) || any(isinf(radiance));
	radiance = bad ? vec3(0.0) : clamp(radiance, vec3(0.0), vec3(NRD_FP16_MAX));
 
	normHitDist = (isnan(normHitDist) || isinf(normHitDist))
		? 0.0 : clamp(normHitDist, 0.0, 1.0);
 
	return vec4(NRD_LinearToYCoCg(radiance), normHitDist);
}
 
vec4 REBLUR_BackEnd_UnpackRadianceAndNormHitDist(vec4 data)
{
	return vec4(NRD_YCoCgToLinear(data.xyz), data.w);
}
 
float SIGMA_FrontEnd_PackPenumbra(float distanceToOccluder, float tanOfLightAngularRadius)
{
	float penumbraSize = distanceToOccluder * tanOfLightAngularRadius;
	float penumbraRadius = penumbraSize * 0.5;
 
	return distanceToOccluder >= NRD_FP16_MAX ? NRD_FP16_MAX : min(penumbraRadius, 32768.0);
}
 
float SIGMA_BackEnd_UnpackShadow(float shadow) { return shadow * shadow; }

// SIGMA_SHADOW_TRANSLUCENCY input: x = fully lit flag, yzw = translucency (visible fraction).
vec4 SIGMA_FrontEnd_PackTranslucency(float distanceToOccluder, vec3 translucency)
{
	return vec4(
		distanceToOccluder >= NRD_FP16_MAX ? 1.0 : 0.0,
		clamp(translucency, vec3(0.0), vec3(1.0)));
}

vec4 SIGMA_BackEnd_UnpackShadowTranslucency(vec4 shadowTranslucency) { return shadowTranslucency * shadowTranslucency; }
 
 
// =====================================================================
// === REBLUR_DIFFUSE_SH (port of NRD 4.17 NRD.hlsli, SH/SG section) ===
// =====================================================================
 
const float NRD_EPS = 1e-6;
const float NRD_PI  = 3.14159265358979323846;
 
struct NRD_SG
{
	float c0;
	vec2  chroma;
	float normHitDist;
 
	vec3  c1;
	float sharpness;
};
 
vec3 NRD_YCoCgToLinear_Corrected(float Y, float Y0, vec2 CoCg)
{
	Y = max(Y, 0.0);
	CoCg *= (Y + NRD_EPS) / (Y0 + NRD_EPS);
 
	return NRD_YCoCgToLinear(vec3(Y, CoCg));
}
 
// out0 -> IN_DIFF_SH0, out1 -> IN_DIFF_SH1
vec4 REBLUR_FrontEnd_PackSh(vec3 radiance, float normHitDist, vec3 direction, out vec4 out1)
{
	bool badRadiance  = any(isnan(radiance)) || any(isinf(radiance));
	bool badDirection = any(isnan(direction)) || any(isinf(direction));
 
	radiance  = badRadiance ? vec3(0.0) : clamp(radiance, vec3(0.0), vec3(NRD_FP16_MAX));
	direction = badDirection ? vec3(0.0) : clamp(direction, vec3(-1.0), vec3(1.0));
 
	normHitDist = (isnan(normHitDist) || isinf(normHitDist))
		? 0.0 : clamp(normHitDist, 0.0, 1.0);
 
	vec3 YCoCg = NRD_LinearToYCoCg(radiance);
 
	out1 = vec4(direction * YCoCg.x, 0.0);
 
	return vec4(YCoCg.x, YCoCg.yz, normHitDist);
}
 
// OUT_DIFF_SH0 / OUT_DIFF_SH1 -> NRD_SG
NRD_SG REBLUR_BackEnd_UnpackSh(vec4 sh0, vec3 sh1)
{
	NRD_SG sg;
	sg.c0          = sh0.x;
	sg.chroma      = sh0.yz;
	sg.normHitDist = sh0.w;
	sg.c1          = sh1;
	sg.sharpness   = 0.0;
 
	return sg;
}
 
// L1 SH diffuse resolve against a (full resolution) shading normal.
vec3 NRD_SH_ResolveDiffuse(NRD_SG sh, vec3 N)
{
	const float k0 = 1.0 / NRD_PI;
	const float k1 = 3.0 / NRD_PI;
 
	float Y = sh.c0 * k0 + dot(sh.c1, N) * k1;
 
	return NRD_YCoCgToLinear_Corrected(Y, sh.c0, sh.chroma);
}
 
float NRD_Pow5(float x)
{
	return pow(clamp(1.0 - x, 0.0, 1.0), 5.0);
}
 
// Burley, linear (perceptual) roughness
float NRD_DiffuseTerm(float roughness, float NoL, float NoV, float VoH)
{
	float f   = 2.0 * VoH * VoH * roughness - 0.5;
	float FdV = f * NRD_Pow5(NoV) + 1.0;
	float FdL = f * NRD_Pow5(NoL) + 1.0;
 
	return FdV * FdL / NRD_PI;
}
 
vec3 NRD_SG_ExtractDirection(NRD_SG sg)
{
	return sg.c1 / max(length(sg.c1), NRD_EPS);
}
 
float NRD_SG_InnerProduct(NRD_SG a, NRD_SG b)
{
	vec3  dir = a.sharpness * a.c1 + b.sharpness * b.c1;
	float d   = length(dir);
 
	float c = exp(d - a.sharpness - b.sharpness);
	c *= 1.0 - exp(-2.0 * d);
	c /= max(d, NRD_EPS);
 
	return 2.0 * NRD_PI * c * a.c0 * b.c0;
}
 
// High quality resolve. roughness is linear (perceptual), not alpha.
vec3 NRD_SG_ResolveDiffuse(NRD_SG sg, vec3 N, vec3 V, float roughness)
{
	vec3  L   = NRD_SG_ExtractDirection(sg);
	float NoL = clamp(dot(N, L), 0.0, 1.0);
 
	NRD_SG light;
	light.sharpness   = 2.0;
	light.c0          = sg.c0 * light.sharpness;
	light.c1          = L;
	light.chroma      = vec2(0.0);
	light.normHitDist = 0.0;
 
	NRD_SG ndf;
	ndf.c0          = 1.0;
	ndf.c1          = N;
	ndf.sharpness   = 2.0;
	ndf.chroma      = vec2(0.0);
	ndf.normHitDist = 0.0;
 
	float Y = NRD_SG_InnerProduct(ndf, light);
 
	vec3  H   = normalize(L + V);
	float NoV = abs(dot(N, V));
	float VoH = abs(dot(V, H));
 
	Y *= NRD_DiffuseTerm(roughness, NoL, NoV, VoH);
	Y *= mix(1.0, mix(1.5, 0.6, roughness), NRD_Pow5(NoV));
 
	Y = max(Y, sg.c0 / NRD_PI);
 
	return NRD_YCoCgToLinear_Corrected(Y, sg.c0, sg.chroma);
}
 
#endif
 