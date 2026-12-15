#ifndef PBR_GLSL
#define PBR_GLSL

// GGX (Trowbridge-Reitz) NDF
float D_GGX(vec3 N, vec3 H, float roughness)
{
	float a = LinearRough(roughness);
	float a2 = a * a;
	float NdotH  = saturate(dot(N,H));
	float NdotH2 = NdotH*NdotH;
	float denom  = (NdotH2 * (a2 - 1.0) + 1.0);
	return a2 / max(PI * denom * denom, 1e-6);
}

// Height-correlated Smith GGX visibility (Frostbite/UE style).
float V_SmithGGXCorrelated(float NdotV, float NdotL, float roughness)
{
	float a = LinearRough(roughness);
	float a2 = a * a;

	float gv = NdotL * sqrt(a2 + (1.0 - a2) * NdotV * NdotV);
	float gl = NdotV * sqrt(a2 + (1.0 - a2) * NdotL * NdotL);
	return 0.5 / max(gv + gl, 1e-6);
}

// Schlick Fresnel (Unreal fast pow variant)
float FRESNEL_POWER_UNREAL(vec3 V, vec3 H) {
	float vdh = saturate(dot(V, H));
	return (-5.55473 * vdh - 6.98316) * vdh;
}

vec3 F_SCHLICK(vec3 V, vec3 H, vec3 F0)
{
	float vdh  = saturate(dot(V, H));
	float f90  = saturate(dot(F0, vec3(50.0 * 0.33)));
	return F0 + (f90 - F0) * pow(2.0, FRESNEL_POWER_UNREAL(V, H));
}

// Disney/Burley diffuse (what frostbite uses)
vec3 DisneyDiffuse(vec3 albedo, float linearRoughness, float NdotV, float NdotL, float LdotH)
{
	linearRoughness    = clamp(linearRoughness, 0.0, 1.0);
	float energyBias   = mix(0.0, 0.5,  linearRoughness);
	float energyFactor = mix(1.0, 1.0 / 1.51, linearRoughness);
	float F_D90        = energyBias + 2.0 * LdotH * LdotH * linearRoughness;

	float F_L = 1.0 + (F_D90 - 1.0) * pow(1.0 - clamp(NdotL, 0.0, 1.0), 5.0);
	float F_V = 1.0 + (F_D90 - 1.0) * pow(1.0 - clamp(NdotV, 0.0, 1.0), 5.0);

	return albedo * (F_L * F_V * energyFactor) * (1.0 / PI);
}

vec3 Lambert(vec3 kD, vec3 albedo) { return kD * albedo / PI; }

// full microfacet spec term for direct lights
vec3 BRDF_Specular(float NdotV, float NdotL, vec3 N, vec3 V, vec3 H, vec3 F0, float roughness)
{
	float D = D_GGX(N, H, roughness);
	float Vv = V_SmithGGXCorrelated(NdotV, NdotL, roughness);
	vec3 F = F_SCHLICK(V, H, F0);
	return (D * Vv) * F; // already includes the 1/(4 NdotV NdotL) via V
}

// Schlick with roughness for IBL (keeps rough metals from going too dark)
vec3 F_SchlickRoughness(vec3 F0, float NoV, float roughness)
{
	return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(1.0 - clamp(NoV, 0.0, 1.0), 5.0);
}

// Roughness-aware specular AO (cheap, view-dependent)
float SpecAO_Conservative(float ao, float NdotV, float rough)
{
	return saturate(pow(NdotV + ao, exp2(-16.0 * rough - 1.0)) - 1.0 + ao);
}

float DielectricF0(float ior, float specularFactor)
{
	float f = (ior - 1.0) / (ior + 1.0);
	return clamp(f * f * specularFactor, 0.02, 0.10);
}

// Charlie sheen NDF (Estevez & Kulla 2017). alpha = perceptual sheen roughness squared, as in glTF.
float D_Charlie(float NdotH, float sheenRough)
{
	float alpha    = max(sheenRough * sheenRough, 1e-4);
	float invAlpha = 1.0 / alpha;
	float sin2h    = max(1.0 - NdotH * NdotH, 1e-4);
	return (2.0 + invAlpha) * pow(sin2h, invAlpha * 0.5) / (2.0 * PI);
}

// Charlie visibility from the Estevez & Kulla Lambda fit (the glTF sheen reference). Ashikhmin's cloth term
// overestimates grazing albedo badly enough that the sheen energy scaling strips the base layer.
float SheenLambdaFit(float cosTheta, float alpha)
{
	float oneMinusAlphaSq = (1.0 - alpha) * (1.0 - alpha);

	float fitA = mix(21.5473,  25.3245, oneMinusAlphaSq);
	float fitB = mix(3.82987,  3.32435, oneMinusAlphaSq);
	float fitC = mix(0.19823,  0.16801, oneMinusAlphaSq);
	float fitD = mix(-1.97760, -1.27393, oneMinusAlphaSq);
	float fitE = mix(-4.32054, -4.85967, oneMinusAlphaSq);

	return fitA / (1.0 + fitB * pow(cosTheta, fitC)) + fitD * cosTheta + fitE;
}

float SheenLambda(float cosTheta, float alpha)
{
	if (cosTheta < 0.5)
		return exp(SheenLambdaFit(cosTheta, alpha));

	return exp(2.0 * SheenLambdaFit(0.5, alpha) - SheenLambdaFit(1.0 - cosTheta, alpha));
}

float V_Sheen(float NdotV, float NdotL, float sheenRough)
{
	float alpha       = max(sheenRough * sheenRough, 1e-6);
	float denominator = (1.0 + SheenLambda(NdotV, alpha) + SheenLambda(NdotL, alpha)) * (4.0 * NdotV * NdotL);
	return clamp(1.0 / max(denominator, 1e-6), 0.0, 1.0);
}

// ----------------------------------------------------------------------------
// Thin-film iridescence (Belcour & Barla 2017), as specified by KHR_materials_iridescence.

const mat3 XYZ_TO_REC709 = mat3(
	 3.2404542, -0.9692660,  0.0556434,
	-1.5371385,  1.8760108, -0.2040259,
	-0.4985314,  0.0415560,  1.0572252);

float IorToFresnel0(float transmittedIor, float incidentIor)
{
	float ratio = (transmittedIor - incidentIor) / (transmittedIor + incidentIor);
	return ratio * ratio;
}

vec3 IorToFresnel0(vec3 transmittedIor, float incidentIor)
{
	vec3 ratio = (transmittedIor - vec3(incidentIor)) / (transmittedIor + vec3(incidentIor));
	return ratio * ratio;
}

vec3 Fresnel0ToIor(vec3 fresnel0)
{
	vec3 sqrtF0 = sqrt(fresnel0);
	return (vec3(1.0) + sqrtF0) / (vec3(1.0) - sqrtF0);
}

float SchlickFresnel(float f0, float cosTheta)
{
	return f0 + (1.0 - f0) * pow(1.0 - saturate(cosTheta), 5.0);
}

vec3 SchlickFresnel(vec3 f0, float cosTheta)
{
	return f0 + (vec3(1.0) - f0) * pow(1.0 - saturate(cosTheta), 5.0);
}

// XYZ colour-matching response to an optical path difference (nm), Fourier-space Gaussian fit.
vec3 ThinFilmSensitivity(float opticalPathDifference, vec3 phaseShift)
{
	float phase = 2.0 * PI * opticalPathDifference * 1.0e-9;

	const vec3 amplitude = vec3(5.4856e-13, 4.4201e-13, 5.2481e-13);
	const vec3 position  = vec3(1.6810e+06, 1.7953e+06, 2.2084e+06);
	const vec3 variance  = vec3(4.3278e+09, 9.3046e+09, 6.6121e+09);

	vec3 xyz =
		amplitude * sqrt(2.0 * PI * variance) *
		cos(position * phase + phaseShift) *
		exp(-(phase * phase) * variance);

	xyz.x +=
		9.7470e-14 * sqrt(2.0 * PI * 4.5282e+09) *
		cos(2.2399e+06 * phase + phaseShift.x) *
		exp(-4.5282e+09 * phase * phase);

	xyz /= 1.0685e-7;

	return XYZ_TO_REC709 * xyz;
}

// Reflectance of an air / film / base stack at the view angle. Replaces the base Fresnel where the film is present.
vec3 EvalIridescence(float outsideIor, float filmIor, float cosTheta1, float filmThicknessNm, vec3 baseF0)
{
	// The film fades out to the base interface as it thins to nothing.
	float effectiveFilmIor = mix(outsideIor, filmIor, smoothstep(0.0, 0.03, filmThicknessNm));

	float iorRatio    = outsideIor / effectiveFilmIor;
	float sinTheta2Sq = iorRatio * iorRatio * (1.0 - cosTheta1 * cosTheta1);
	float cosTheta2Sq = 1.0 - sinTheta2Sq;

	if (cosTheta2Sq < 0.0)
		return vec3(1.0);   // total internal reflection inside the film

	float cosTheta2 = sqrt(cosTheta2Sq);

	// Outside -> film interface
	float filmF0       = IorToFresnel0(effectiveFilmIor, outsideIor);
	float reflect12    = SchlickFresnel(filmF0, cosTheta1);
	float transmit121  = 1.0 - reflect12;
	float phase12      = effectiveFilmIor < outsideIor ? PI : 0.0;
	float phase21      = PI - phase12;

	// Film -> base interface
	vec3 baseIor     = Fresnel0ToIor(clamp(baseF0, vec3(0.0), vec3(0.9999)));
	vec3 baseFilmF0  = IorToFresnel0(baseIor, effectiveFilmIor);
	vec3 reflect23   = SchlickFresnel(baseFilmF0, cosTheta2);
	vec3 phase23     = vec3(
		baseIor.r < effectiveFilmIor ? PI : 0.0,
		baseIor.g < effectiveFilmIor ? PI : 0.0,
		baseIor.b < effectiveFilmIor ? PI : 0.0);

	float opticalPathDifference = 2.0 * effectiveFilmIor * filmThicknessNm * cosTheta2;
	vec3  phase                 = vec3(phase21) + phase23;

	vec3 reflect123     = clamp(reflect12 * reflect23, vec3(1e-5), vec3(0.9999));
	vec3 amplitude123   = sqrt(reflect123);
	vec3 transmitted    = transmit121 * transmit121 * reflect23 / (vec3(1.0) - reflect123);

	vec3 reflectance = reflect12 + transmitted;

	vec3 interference = transmitted - transmit121;
	for (int order = 1; order <= 2; ++order)
	{
		interference *= amplitude123;
		vec3 sensitivity = 2.0 * ThinFilmSensitivity(float(order) * opticalPathDifference, float(order) * phase);
		reflectance += interference * sensitivity;
	}

	return max(reflectance, vec3(0.0));
}

// Multi-scatter energy compensation.
// DFG LUT (brdf.x/.y) is split-sum from Karis (UE4 2013) / Frostbite 2014.
// Compensation term is Fdez-Aguera 2019; F_avg/21 from Kulla-Conty 2017.
// Returns a multiplier to apply onto single-scatter spec (FssEss = F0*brdf.x + brdf.y).
vec3 MultiScatterEnergyComp(vec3 F0, vec2 brdf)
{
	float Ess  = brdf.x + brdf.y;                  // achromatic single-scatter energy
	float Ems  = 1.0 - Ess;                        // energy lost after one scatter
	vec3  Favg = F0 + (1.0 - F0) / 21.0;           // Kulla-Conty average Fresnel
	vec3  FmsEms = Ems * Favg / max(1.0 - Favg * Ems, 1e-4);
	return 1.0 + FmsEms;
}

#endif
