#ifndef LIGHTING_GLSL
#define LIGHTING_GLSL

#include "common.glsl"
#include "pbr.glsl"
#include "depth.glsl"
#include "atmosphere_lighting.glsl"
#include "world_probe.glsl"

struct Surface
{
	vec3  worldPos;
	vec3  N;
	vec3  V;
	vec3  diffuseAlbedo;
	vec3  F0;
	vec3  kD;
	vec3  multiScatter;
	vec3  specularAlbedo;      // directional albedo of the base specular: iridescence and multi-scatter included
	vec2  brdf;
	float rough;
	float NdotV;

	uint  shadingModel;
	float diffuseTrans;

	float clearcoat;
	float clearcoatRough;
	vec3  clearcoatN;
	float clearcoatNdotV;
	float clearcoatFresnel;    // coat reflectance at the view angle times coverage: what the coat takes from below
	float clearcoatAlbedo;

	vec3  sheenColor;
	float sheenRough;
	float sheenAlbedo;
	float sheenScaling;        // energy the sheen layer leaves for the base

	float iridescence;
	float iridescenceIor;
	float iridescenceThickness; // nm
	vec3  iridescenceFresnel;
};

struct LightSample
{
	vec3  diffuse;
	vec3  specular;
	float NdotL;
	float transNdotL;
};

const float CLEARCOAT_F0        = 0.04;
const float CLEARCOAT_MIN_ROUGH = 0.03;
const float SHEEN_MIN_ROUGH     = 0.07;

float maxComponent3(vec3 value)
{
	return max(value.r, max(value.g, value.b));
}

// Factor-level surface. Callers with UVs add texture inputs with applyMaterialLobeTextures,
// then finalizeSurfaceLobes. makeSurface does both for factor-only callers (RT hits, debug views).
Surface makeSurfaceBase(
	vec3 worldPos, vec3 N, vec3 cameraPosWS,
	vec3 albedo, float metal, float rough, Material mat, uint brdfID)
{
	Surface s;
	s.worldPos      = worldPos;
	s.N             = N;
	s.V             = normalize(cameraPosWS - worldPos);
	s.NdotV         = max(dot(N, s.V), 0.0);
	s.rough         = rough;

	float dielF0    = DielectricF0(mat.ior, mat.specularFactor);
	s.F0            = mix(vec3(dielF0), albedo, metal);
	s.diffuseAlbedo = albedo * (1.0 - metal);
	s.brdf          = SampleTexture(brdfID, vec2(s.NdotV, rough)).rg;
	s.multiScatter  = MultiScatterEnergyComp(s.F0, s.brdf);
	s.kD            = 1.0 - F_SchlickRoughness(s.F0, s.NdotV, rough);

	s.shadingModel  = mat.shadingModel;
	s.diffuseTrans  = mat.diffuseTransFactor;

	s.clearcoat      = mat.clearcoatFactor;
	s.clearcoatRough = max(mat.clearcoatRough, CLEARCOAT_MIN_ROUGH);
	s.clearcoatN     = N;

	s.sheenColor = mat.sheenColor;
	s.sheenRough = max(mat.sheenRough, SHEEN_MIN_ROUGH);

	s.iridescence          = mat.iridescenceFactor;
	s.iridescenceIor       = mat.iridescenceIor;
	s.iridescenceThickness = mat.iridescenceThicknessMax;
	return s;
}

// glTF channel conventions. The clearcoat normal is left to the caller: it needs the tangent frame.
void applyMaterialLobeTextures(inout Surface s, Material mat, vec2 uv, vec2 uvDdx, vec2 uvDdy)
{
	if (s.clearcoat > 0.0)
	{
		s.clearcoat *= SampleTextureGradTAA(mat.clearcoatID, uv, uvDdx, uvDdy).r;

		float coatRough = mat.clearcoatRough * SampleTextureGradTAA(mat.clearcoatRoughID, uv, uvDdx, uvDdy).g;
		s.clearcoatRough = max(coatRough, CLEARCOAT_MIN_ROUGH);
	}

	if (maxComponent3(s.sheenColor) > 0.0)
	{
		s.sheenColor *= SampleTextureGradTAA(mat.sheenColorID, uv, uvDdx, uvDdy).rgb;

		float sheenRough = mat.sheenRough * SampleTextureGradTAA(mat.sheenRoughID, uv, uvDdx, uvDdy).a;
		s.sheenRough = max(sheenRough, SHEEN_MIN_ROUGH);
	}

	if (s.iridescence > 0.0)
	{
		s.iridescence *= SampleTextureGradTAA(mat.iridescenceID, uv, uvDdx, uvDdy).r;

		// No thickness texture resolves to white, which lands on the maximum as the extension specifies.
		float thicknessBlend = SampleTextureGradTAA(mat.iridescenceThicknessID, uv, uvDdx, uvDdy).g;
		s.iridescenceThickness = mix(mat.iridescenceThicknessMin, mat.iridescenceThicknessMax, thicknessBlend);
	}
}

void finalizeSurfaceLobes(inout Surface s, uint brdfID)
{
	vec3 singleScatter = s.F0 * s.brdf.x + s.brdf.y;

	s.iridescenceFresnel = s.F0;
	if (s.iridescence > 0.0)
	{
		s.iridescenceFresnel = EvalIridescence(1.0, s.iridescenceIor, s.NdotV, s.iridescenceThickness, s.F0);

		vec3 filmScatter = s.iridescenceFresnel * (s.brdf.x + s.brdf.y);
		singleScatter    = mix(singleScatter, filmScatter, s.iridescence);

		vec3 baseFresnel = F_SchlickRoughness(s.F0, s.NdotV, s.rough);
		s.kD = 1.0 - mix(baseFresnel, vec3(maxComponent3(s.iridescenceFresnel)), s.iridescence);
	}
	s.specularAlbedo = singleScatter * s.multiScatter;

	s.clearcoatNdotV   = max(dot(s.clearcoatN, s.V), 1e-4);
	s.clearcoatFresnel = 0.0;
	s.clearcoatAlbedo  = 0.0;
	if (s.clearcoat > 0.0)
	{
		vec2 coatBrdf = SampleTexture(brdfID, vec2(s.clearcoatNdotV, s.clearcoatRough)).rg;

		s.clearcoatFresnel = SchlickFresnel(CLEARCOAT_F0, s.clearcoatNdotV) * s.clearcoat;
		s.clearcoatAlbedo  = (CLEARCOAT_F0 * coatBrdf.x + coatBrdf.y) * s.clearcoat;
	}

	s.sheenAlbedo  = 0.0;
	s.sheenScaling = 1.0;
	float sheenMax = maxComponent3(s.sheenColor);
	if (sheenMax > 0.0)
	{
		s.sheenAlbedo  = SampleTexture(brdfID, vec2(s.NdotV, s.sheenRough)).b;
		s.sheenScaling = max(1.0 - sheenMax * s.sheenAlbedo, 0.0);
	}
}

Surface makeSurface(
	vec3 worldPos, vec3 N, vec3 cameraPosWS,
	vec3 albedo, float metal, float rough, Material mat, uint brdfID)
{
	Surface s = makeSurfaceBase(worldPos, N, cameraPosWS, albedo, metal, rough, mat, brdfID);
	finalizeSurfaceLobes(s, brdfID);
	return s;
}

// Base GGX lobe times cosine, film Fresnel blended in where iridescent.
vec3 specularLobe(Surface s, vec3 H, float NdotL, float rough)
{
	float D   = D_GGX(s.N, H, rough);
	float Vis = V_SmithGGXCorrelated(s.NdotV, NdotL, rough);

	vec3 F = F_SCHLICK(s.V, H, s.F0);
	if (s.iridescence > 0.0)
		F = mix(F, s.iridescenceFresnel, s.iridescence);

	return (D * Vis) * F * s.multiScatter * NdotL;
}

float sheenLobe(Surface s, vec3 L)
{
	if (s.sheenAlbedo <= 0.0) return 0.0;

	float NdotL = max(dot(s.N, L), 0.0);
	if (NdotL <= 0.0) return 0.0;

	vec3 H = normalize(s.V + L);
	return D_Charlie(saturate(dot(s.N, H)), s.sheenRough) * V_Sheen(max(s.NdotV, 1e-4), NdotL, s.sheenRough) * NdotL;
}

float clearcoatLobe(Surface s, vec3 L, float coatRough)
{
	if (s.clearcoat <= 0.0) return 0.0;

	float coatNdotL = max(dot(s.clearcoatN, L), 0.0);
	if (coatNdotL <= 0.0) return 0.0;

	vec3  H     = normalize(s.V + L);
	float D     = D_GGX(s.clearcoatN, H, coatRough);
	float Vis   = V_SmithGGXCorrelated(s.clearcoatNdotV, coatNdotL, coatRough);
	float F     = SchlickFresnel(CLEARCOAT_F0, dot(s.V, H));
	return D * Vis * F * s.clearcoat * coatNdotL;
}

// glTF layering: sheen over the base, coat over everything. Sheen lands in the diffuse term because it is a
// broad fabric lobe the RT reflection never carries, so it has to survive the specular hand-off.
void applyLayeredLobes(inout LightSample r, Surface s, float sheenCos, float coatCos, vec3 radiance)
{
	float coatTransmit = 1.0 - s.clearcoatFresnel;
	float baseScale    = s.sheenScaling * coatTransmit;

	r.diffuse  *= baseScale;
	r.specular *= baseScale;

	r.diffuse  += s.sheenColor * (sheenCos * coatTransmit) * radiance;
	r.specular += vec3(coatCos) * radiance;
}

LightSample evaluateDirectional(Surface s, vec3 L, vec3 radiance)
{
	LightSample r;
	r.diffuse    = vec3(0.0);
	r.specular   = vec3(0.0);
	r.NdotL      = max(dot(s.N, L), 0.0);
	r.transNdotL = 0.0;

	vec3  H     = normalize(s.V + L);
	float LdotH = max(dot(L, H), 0.0);

	if (s.diffuseTrans > 0.0)
	{
		r.transNdotL = max(dot(-s.N, L), 0.0);
		if (r.transNdotL > 0.0)
		{
			r.diffuse += DisneyDiffuse(s.diffuseAlbedo, s.rough, s.NdotV, r.transNdotL, LdotH)
					   * radiance * r.transNdotL * s.diffuseTrans;
		}
	}

	if (r.NdotL > 0.0)
	{
		r.diffuse  += DisneyDiffuse(s.diffuseAlbedo, s.rough, s.NdotV, r.NdotL, LdotH) * radiance * r.NdotL;
		r.specular  = specularLobe(s, H, r.NdotL, s.rough) * radiance;
	}

	applyLayeredLobes(r, s, sheenLobe(s, L), clearcoatLobe(s, L, s.clearcoatRough), radiance);
	return r;
}

vec4 sampleReflection(
	sampler2D reflectTex, sampler2D depthTex,
	vec2 uv, float centerViewZ, vec2 halfTexel,
	float depthLinearizeMult, float depthLinearizeAdd)
{
	vec2 f    = fract(uv / halfTexel - 0.5);
	vec2 base = (floor(uv / halfTexel - 0.5) + 0.5) * halfTexel;

	vec4  sum  = vec4(0.0);
	float wSum = 0.0;

	for (int i = 0; i < 4; ++i)
	{
		vec2 o     = vec2(float(i & 1), float(i >> 1));
		vec2 tapUV = clamp(base + o * halfTexel, halfTexel * 0.5, 1.0 - halfTexel * 0.5);

		float bilinear = mix(1.0 - f.x, f.x, o.x) * mix(1.0 - f.y, f.y, o.y);

		float rawDepth = textureLod(depthTex, tapUV, 0.0).r;
		if (rawDepth <= 0.0) continue;

		float z = screenToViewDepth(rawDepth, depthLinearizeMult, depthLinearizeAdd);
		float w = bilinear / (1.0 + abs(z - centerViewZ) * 8.0);

		sum  += textureLod(reflectTex, tapUV, 0.0) * w;
		wSum += w;
	}

	return wSum > 0.0 ? sum / wSum : vec4(0.0);
}

vec4 SampleReflectionBilateral(
	SceneData scene,
	vec2 uv,
	vec2 reflectHalfTexel,
	float centerViewZ,
	sampler2D depthTex,
	sampler2D reflectDenoised)
{
	vec2  hp   = uv / reflectHalfTexel - 0.5;
	ivec2 base = ivec2(floor(hp));
	vec2  f    = hp - vec2(base);

	float bw[4]  = float[4]((1.0-f.x)*(1.0-f.y), f.x*(1.0-f.y),
							(1.0-f.x)*f.y,       f.x*f.y);
	ivec2 off[4] = ivec2[4](ivec2(0,0), ivec2(1,0), ivec2(0,1), ivec2(1,1));

	ivec2 halfMax = textureSize(reflectDenoised, 0) - 1;
	vec2  vpSize  = scene.renderExtentSize.xy;

	vec4  sum  = vec4(0.0);
	float wsum = 0.0;

	for (int i = 0; i < 4; ++i)
	{
		ivec2 h    = clamp(base + off[i], ivec2(0), halfMax);
		vec2  huv  = (vec2(h) + 0.5) * reflectHalfTexel;
		ivec2 full = clamp(ivec2(huv * vpSize), ivec2(0), ivec2(vpSize) - 1);

		float z = screenToViewDepth(texelFetch(depthTex, full, 0).r,
					scene.depthLinearizeMult, scene.depthLinearizeAdd);

		float w = bw[i] * exp(-abs(z - centerViewZ) / max(centerViewZ * 0.02, 1e-4));

		sum  += texelFetch(reflectDenoised, h, 0) * w;
		wsum += w;
	}

	return wsum > 1e-5
		? sum / wsum
		: texelFetch(reflectDenoised, clamp(base, ivec2(0), halfMax), 0);
}

float specularAAAnalytic(float roughness, vec3 dndx, vec3 dndy)
{
	float normalVariance = dot(dndx, dndx) + dot(dndy, dndy);
	float filteredRoughness2 = roughness * roughness + normalVariance;
	return clamp(sqrt(filteredRoughness2), 0.04, 1.0);
}

float RefractionLod(float rough, float ior, float mipCount)
{
	float r = rough * clamp(ior * 2.0 - 2.0, 0.0, 1.0);
	return r * (mipCount - 1.0);
}

vec3 EvaluateTransmission(
	Surface s, mat4 viewProj, sampler2D refractionColor, float mipCount,
	float ior, float thickness, vec3 modelScale,
	vec3 attenColor, float attenDist)
{
	vec3 refractDir = refract(-s.V, s.N, 1.0 / max(ior, 1.0));
	if (dot(refractDir, refractDir) < 1e-6) return vec3(0.0);

	vec3 refractionRay = normalize(refractDir) * thickness * modelScale;
	vec3 exitPos       = s.worldPos + refractionRay;

	vec4 clip = viewProj * vec4(exitPos, 1.0);
	if (clip.w <= 0.0) return vec3(0.0);

	vec4 entryClip = viewProj * vec4(s.worldPos, 1.0);
	vec2 entryUV   = entryClip.xy / entryClip.w * 0.5 + 0.5;
	vec2 exitUV    = clip.xy / clip.w * 0.5 + 0.5;

	vec2 offset = exitUV - entryUV;
	float offLen = length(offset);
	if (offLen > MAX_REFRACT_OFFSET)
		offset *= MAX_REFRACT_OFFSET / offLen;

	vec2 uv = clamp(entryUV + offset, vec2(0.0), vec2(1.0));

	float iorFade = clamp(ior * 2.0 - 2.0, 0.0, 1.0);
	float lod     = s.rough * iorFade * (mipCount - 1.0);

	vec3 behind = textureLod(refractionColor, uv, lod).rgb;

	float thicknessWS = length(refractionRay);
	vec3 transmittance = vec3(1.0);
	if (attenDist > 0.0 && thicknessWS > 0.0)
		transmittance = exp(log(max(attenColor, vec3(1e-4))) * (thicknessWS / attenDist));

	return behind * transmittance * s.diffuseAlbedo * s.kD;
}

vec3 sampleAtmosphereSpecular(vec3 V, vec3 N, float roughness, vec3 F0, vec2 brdf)
{
	vec3 R = reflect(-V, N);
	return atmospherePrefilteredRadiance(R, roughness) * (F0 * brdf.x + brdf.y);
}

float probeCoverage(WPLighting wp)
{
	return wp.valid ? clamp(wp.coverage, 0.0, 1.0) : 0.0;
}

// Returns E/pi, ready for multiplication by diffuse reflectance.
vec3 probeBounceLighting(WPLighting wp)
{
	return max(wp.bounce, vec3(0.0)) * probeCoverage(wp);
}

// Incident radiance for a specular lobe: the traced reflection where RT covers it, the prefiltered sky where the
// sky is visible, and the diffuse GI field for the rest (rough lobes, occluded sky).
vec3 ambientSpecularRadiance(
	vec3 reflectDir, float rough, vec3 giRadiance, float skyVisibility,
	vec3 tracedRadiance, float rtWeight)
{
	if (rtWeight >= 1.0)
		return tracedRadiance;

	vec3 fallback = giRadiance * (1.0 - skyVisibility);
	if (skyVisibility > 0.0)
		fallback += atmospherePrefilteredRadiance(reflectDir, rough) * skyVisibility;

	return mix(fallback, tracedRadiance, rtWeight);
}

// irradiance: sky E (zero when the caller's GI already carries sky).
// giRadiance: E / pi. skyVisibility only scales the prefiltered-atmosphere fallback where RT does not cover.
void evaluateAmbient(
	out vec3 ambientDiffuse,
	out vec3 ambientSpecular,
	Surface s,
	vec3 irradiance,
	vec3 giRadiance,
	float skyVisibility,
	vec4 rtSpec)
{
	float visibility     = saturate(skyVisibility);
	float rtWeight       = saturate(rtSpec.a);
	vec3  tracedRadiance = max(rtSpec.rgb, vec3(0.0));
	vec3  diffuseIncident = irradiance * (1.0 / PI) + giRadiance;

	float coatTransmit = 1.0 - s.clearcoatFresnel;
	float baseScale    = s.sheenScaling * coatTransmit;

	vec3 baseRadiance = ambientSpecularRadiance(
		reflect(-s.V, s.N), s.rough, giRadiance, visibility, tracedRadiance, rtWeight);

	ambientDiffuse  = s.kD * s.diffuseAlbedo * diffuseIncident * baseScale;
	ambientSpecular = s.specularAlbedo * baseRadiance * baseScale;

	// Sheen is broad enough that the diffuse incident field stands in for its prefiltered radiance.
	if (s.sheenAlbedo > 0.0)
		ambientDiffuse += s.sheenColor * (s.sheenAlbedo * coatTransmit) * diffuseIncident;

	// The traced reflection follows the base lobe, so a glossy coat over a rough base reads blurrier than it is.
	if (s.clearcoat > 0.0)
	{
		vec3 coatRadiance = ambientSpecularRadiance(
			reflect(-s.V, s.clearcoatN), s.clearcoatRough, giRadiance, visibility, tracedRadiance, rtWeight);

		ambientSpecular += s.clearcoatAlbedo * coatRadiance;
	}
}

// =============================================
// === CLUSTER SHADING FUNCTIONS DEFINITIONS ===

float radiusAttenuation(float distanceToLight, float radius)
{
	float x  = distanceToLight / max(radius, 1e-6);
	float x2 = x * x;
	float t  = saturate(1.0 - x2 * x2);
	return t * t;
}

float windowedInverseSquare(float distanceToLight, float clampedDistance, float radius)
{
	float invDistance2 = 1.0 / max(clampedDistance * clampedDistance, 1e-4);
	float invRadius2   = 1.0 / max(radius * radius, 1e-4);
	float biased       = max(invDistance2 - invRadius2, 0.0);
	return biased * radiusAttenuation(distanceToLight, radius);
}

float inverseSquareAttenuation(float distanceToLight)
{
	float d2 = max(distanceToLight * distanceToLight, 1e-4);
	return 1.0 / d2;
}

float spotConeFactor(vec3 lightDirWS, vec3 L_ws, float innerCos, float outerCos)
{
	float cosAngle = dot(normalize(lightDirWS), normalize(-L_ws));
	float denom    = max(innerCos - outerCos, 1e-6);
	float t        = saturate((cosAngle - outerCos) / denom);
	return t * t;
}

vec3 ClosestPointOnSegment(vec3 p, vec3 a, vec3 b)
{
	vec3 ab = b - a;
	float t = saturate(dot(p - a, ab) / max(dot(ab, ab), 1e-6));
	return a + ab * t;
}

vec3 ClosestPointOnRay(vec3 origin, vec3 dir, vec3 a, vec3 b)
{
	vec3 ab   = b - a;
	vec3 ao   = a - origin;
	float abD = dot(ab, dir);
	float ab2 = dot(ab, ab);
	float aoD = dot(ao, dir);

	float denom = ab2 - abD * abD;
	if (abs(denom) < 1e-6) return a;

	float t = saturate((abD * aoD - dot(ao, ab)) / denom);
	return a + ab * t;
}

LightSample evaluateAreaLight(
	Surface s, vec3 lightPosWS, vec3 lightAxisWS,
	float sourceRadius, float sourceLength, vec3 radiance)
{
	LightSample r;
	r.diffuse    = vec3(0.0);
	r.specular   = vec3(0.0);
	r.NdotL      = 0.0;
	r.transNdotL = 0.0;

	vec3 p0 = lightPosWS;
	vec3 p1 = lightPosWS;
	if (sourceLength > 0.0)
	{
		vec3 halfLight = lightAxisWS * (sourceLength * 0.5);
		p0 = lightPosWS - halfLight;
		p1 = lightPosWS + halfLight;
	}

	vec3  diffusePoint = (sourceLength > 0.0)
		? ClosestPointOnSegment(s.worldPos, p0, p1)
		: lightPosWS;

	vec3  toDiffuse = diffusePoint - s.worldPos;
	float distD     = max(length(toDiffuse), 1e-6);
	vec3  Ld        = toDiffuse / distD;

	r.NdotL = max(dot(s.N, Ld), 0.0);
	if (r.NdotL <= 0.0) return r;

	vec3 R = reflect(-s.V, s.N);

	vec3 axisPoint = (sourceLength > 0.0)
		? ClosestPointOnRay(s.worldPos, R, p0, p1)
		: lightPosWS;

	vec3  toAxis      = axisPoint - s.worldPos;
	vec3  centerToRay = dot(toAxis, R) * R - toAxis;
	float ctrLen      = max(length(centerToRay), 1e-6);
	vec3  closest     = toAxis + centerToRay * saturate(sourceRadius / ctrLen);

	float distS = max(length(closest), 1e-6);
	vec3  Ls    = closest / distS;

	float alpha      = LinearRough(s.rough);
	float alphaPrime = saturate(alpha + sourceRadius / (2.0 * distS));

	float energy = alpha / max(alphaPrime, 1e-6);
	energy *= energy;

	if (sourceLength > 0.0)
		energy *= alpha / max(saturate(alpha + sourceLength / (2.0 * distS)), 1e-6);

	float NdotLs = max(dot(s.N, Ls), 0.0);
	vec3  e       = radiance * r.NdotL;

	float LdotH = max(dot(Ld, normalize(s.V + Ld)), 0.0);
	r.diffuse = DisneyDiffuse(s.diffuseAlbedo, s.rough, s.NdotV, r.NdotL, LdotH) * e;

	if (NdotLs > 0.0)
	{
		vec3 H = normalize(s.V + Ls);
		r.specular = specularLobe(s, H, NdotLs, sqrt(alphaPrime)) * energy * radiance;
	}

	// Coat gets the same representative-point widening as the base, from its own roughness.
	float coatCos = 0.0;
	if (s.clearcoat > 0.0)
	{
		float coatAlpha      = LinearRough(s.clearcoatRough);
		float coatAlphaPrime = saturate(coatAlpha + sourceRadius / (2.0 * distS));

		float coatEnergy = coatAlpha / max(coatAlphaPrime, 1e-6);
		coatEnergy *= coatEnergy;

		coatCos = clearcoatLobe(s, Ls, sqrt(coatAlphaPrime)) * coatEnergy;
	}

	applyLayeredLobes(r, s, sheenLobe(s, Ld), coatCos, radiance);
	return r;
}

LightSample evaluateLocalLight(LocalLight light, Surface s, vec3 cameraPosWS)
{
	LightSample r;
	r.diffuse    = vec3(0.0);
	r.specular   = vec3(0.0);
	r.NdotL      = 0.0;
	r.transNdotL = 0.0;

	vec3  toLight = light.position - s.worldPos;
	float dist    = length(toLight);
	if (dist >= light.radius) return r;

	vec3  L         = toLight / max(dist, 1e-6);
	float attenDist = max(dist, light.sourceRadius);

	float atten = windowedInverseSquare(dist, attenDist, light.radius);

	if ((light.flags & LIGHT_FLAG_SPOT) != 0u)
		atten *= spotConeFactor(light.direction, L, light.innerCos, light.outerCos);

	if (atten <= 0.0) return r;

	vec3  radiance    = light.color * light.intensity * atten;
	float radianceLum = luminance(radiance);

	if (radianceLum <= LIGHT_CULL_NITS) return r;

	radiance *= smoothstep(LIGHT_CULL_NITS, LIGHT_CULL_NITS * 4.0, radianceLum);

	if (light.sourceRadius > 0.0 || light.sourceLength > 0.0)
		return evaluateAreaLight(s, light.position, light.direction,
			light.sourceRadius, light.sourceLength, radiance);

	return evaluateDirectional(s, L, radiance);
}

#endif