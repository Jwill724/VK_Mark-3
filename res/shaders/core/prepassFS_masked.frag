#version 460

#extension GL_ARB_separate_shader_objects : require
#extension GL_GOOGLE_include_directive : require

#include "../include/common.glsl"

// 1 = per-frame dithered cutout (TAA-smoothed edges, unstable G-buffer for denoisers)
// 0 = stable cutout at the coverage midpoint
#define HASHED_ALPHA_TEMPORAL 0

const uint  HASHED_ALPHA_PERIOD = 8u;
const float HASHED_ALPHA_GOLDEN = 0.618034;

layout(location = 0) in vec3 inViewNormal;
layout(location = 1) in vec2 inUV;
layout(location = 2) flat in uint inMaterialID;
layout(location = 3) flat in uint inPackedID;

layout(location = 0) out uvec2 outVisibility;
layout(location = 1) out vec2 outViewSpaceNormal;

void main()
{
	Material  mat   = getMaterialBuffer().materials[inMaterialID];
	SceneData scene = getSceneData();

	float alpha = SampleTextureBias(mat.albedoID, inUV, 0.0).a * mat.colorFactor.a;

	// sharpen alpha around the cutoff so the coverage ramp spans about one pixel at any mip
	float alphaWidth = max(fwidth(alpha), 1e-4);
	float coverage   = saturate((alpha - mat.alphaCutoff) / alphaWidth + 0.5);

#if HASHED_ALPHA_TEMPORAL
	bool  temporalOn = scene.taaMipParams.x != 0.0;
	float frameShift = temporalOn ? float(scene.temporal.x % HASHED_ALPHA_PERIOD) * HASHED_ALPHA_GOLDEN : 0.0;
	float threshold  = temporalOn ? fract(interleavedGradientNoise(gl_FragCoord.xy) + frameShift) : 0.5;
#else
	float threshold = 0.5;
#endif

	if (coverage <= threshold) discard;

	outVisibility = uvec2(inPackedID, uint(gl_PrimitiveID) | uint(gl_FrontFacing));

	vec3 n = inViewNormal;
	if (!gl_FrontFacing) n = -n;
	outViewSpaceNormal = octEncode(n);
}