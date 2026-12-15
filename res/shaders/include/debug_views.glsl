#ifndef DEBUG_VIEWS_GLSL
#define DEBUG_VIEWS_GLSL

// Must match RD::DebugView
const uint DBG_OFF                   = 0u;

// Material
const uint DBG_ALBEDO                = 1u;
const uint DBG_NORMALS               = 2u;
const uint DBG_ROUGHNESS             = 3u;
const uint DBG_METALLIC              = 4u;

// Geometry
const uint DBG_VIS_INSTANCE          = 5u;
const uint DBG_VIS_TRIANGLE          = 6u;
const uint DBG_VIS_LOD               = 7u;
const uint DBG_MESHLETS              = 8u;
const uint DBG_MOTION_VECTORS        = 9u;

// Shadows
const uint DBG_SS_SHADOWS            = 10u;
const uint DBG_CASCADES              = 11u;
const uint DBG_RT_SHADOWS            = 12u;
const uint DBG_GI_SHADOW_VISIBILITY  = 13u;
const uint DBG_GI_SHADOW_TILES       = 14u;

// Global illumination
const uint DBG_RTGI_BOUNCE           = 15u;
const uint DBG_RTGI_IRRADIANCE       = 16u;
const uint DBG_RTGI_RAW              = 17u;
const uint DBG_RTGI_HIT_DISTANCE     = 18u;
const uint DBG_RESTIR_SAMPLE_COUNT   = 19u;
const uint DBG_RESTIR_VIRTUAL        = 20u;

// Reflections
const uint DBG_RT_REFLECTIONS        = 21u;
const uint DBG_RT_REFLECT_HIT_DIST   = 22u;

// RT lights
const uint DBG_RT_LIGHTS_DIRECT      = 23u;
const uint DBG_RT_LIGHTS_EMISSIVE    = 24u;
const uint DBG_EMISSIVE_LIGHT_STATUS = 25u;
const uint DBG_REGIR_CELLS           = 26u;
const uint DBG_REGIR_LIGHT_MIX       = 27u;

const uint DBG_COUNT                 = 28u;

// Must match RD::DBG_CAPS_TEMPORAL_RESOLVE. These are written into HDRScene by opaque lighting
// and resolved by TAA like the final image; everything else is drawn after TAA by gbuffer_view.
bool debugViewResolvesThroughTAA(uint view)
{
	return view == DBG_RT_SHADOWS
		|| view == DBG_RTGI_BOUNCE
		|| view == DBG_RTGI_IRRADIANCE
		|| view == DBG_RT_REFLECTIONS;
}

// Scalar views stored as [0,1] data rather than exposed radiance.
bool debugViewIsData(uint view)
{
	return view == DBG_RT_SHADOWS;
}

// Display-referred data value -> linear value the sRGB swapchain encodes back to the same number.
vec3 debugEncodeData(vec3 value)
{
	return sRGBToLinear(clamp(value, vec3(0.0), vec3(1.0)));
}

vec3 debugEncodeData(float value)
{
	return debugEncodeData(vec3(value));
}

vec3 debugHashColor(uint v)
{
	float f = float(v);
	return vec3(hash(vec2(f, 17.0)), hash(vec2(f, 71.0)), hash(vec2(f, 131.0)));
}

vec3 debugLodColor(uint lodIdx)
{
	if (lodIdx == LOD_IDX_LOD0) return vec3(0.0, 1.0, 0.0);
	if (lodIdx == LOD_IDX_LOD1) return vec3(0.6, 1.0, 0.0);
	if (lodIdx == LOD_IDX_LOD2) return vec3(1.0, 0.7, 0.0);
	if (lodIdx == LOD_IDX_LOD3) return vec3(1.0, 0.2, 0.0);
	if (lodIdx == LOD_IDX_BASE) return vec3(0.2, 0.5, 1.0);
	return vec3(1.0, 0.0, 1.0);
}

vec3 debugCascadeOverlay(vec3 albedo, uint cascadeIdx)
{
	return mix(albedo, cascadeColor(cascadeIdx), 0.6);
}

// Turbo (Mikhailov 2019), polynomial fit. Input [0,1], output sRGB-ish display color.
vec3 debugHeatColor(float t)
{
	const vec4 kRedVec4   = vec4(0.13572138, 4.61539260, -42.66032258, 132.13108234);
	const vec4 kGreenVec4 = vec4(0.09140261, 2.19418839, 4.84296658, -14.18503333);
	const vec4 kBlueVec4  = vec4(0.10667330, 12.64194608, -60.58204836, 110.36276771);
	const vec2 kRedVec2   = vec2(-152.94239396, 59.28637943);
	const vec2 kGreenVec2 = vec2(4.27729857, 2.82956604);
	const vec2 kBlueVec2  = vec2(-89.90310912, 27.34824973);

	t = clamp(t, 0.0, 1.0);

	vec4 v4 = vec4(1.0, t, t * t, t * t * t);
	vec2 v2 = v4.zw * v4.z;

	vec3 color = vec3(
		dot(v4, kRedVec4)   + dot(v2, kRedVec2),
		dot(v4, kGreenVec4) + dot(v2, kGreenVec2),
		dot(v4, kBlueVec4)  + dot(v2, kBlueVec2));

	return sRGBToLinear(clamp(color, vec3(0.0), vec3(1.0)));
}

vec3 debugHueColor(float hue)
{
	vec3 rgb = clamp(abs(fract(hue + vec3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0, 0.0, 1.0);
	return rgb;
}

// Direction as hue, magnitude as brightness. velocityPixels is screen-space motion in pixels.
vec3 debugMotionColor(vec2 velocityPixels, float fullScalePixels)
{
	float magnitude = length(velocityPixels);
	if (magnitude < 1e-3)
		return vec3(0.0);

	float hue       = atan(velocityPixels.y, velocityPixels.x) * (0.5 / PI) + 0.5;
	float intensity = clamp(magnitude / max(fullScalePixels, 1e-3), 0.0, 1.0);

	return sRGBToLinear(debugHueColor(hue) * intensity);
}

// Shown when a view's producer is off this frame, so stale history is never mistaken for signal.
vec3 debugUnavailable(ivec2 px)
{
	bool checker = (((px.x >> 4) ^ (px.y >> 4)) & 1) != 0;
	return checker ? vec3(0.25, 0.0, 0.25) : vec3(0.02);
}

#endif
