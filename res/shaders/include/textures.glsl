#ifndef TEXTURES_GLSL
#define TEXTURES_GLSL

// ==============================
// === GLOBAL BINDLESS IMAGES ===
// ==============================
layout(set = GLOBAL_SET, binding = GLOBAL_BINDING_SAMPLER_CUBE)
uniform samplerCube envMaps[];

layout(set = GLOBAL_SET, binding = GLOBAL_BINDING_COMBINED_SAMPLER)
uniform sampler2D combinedSamplers[];

layout(set = GLOBAL_SET, binding = GLOBAL_BINDING_COMBINED_SAMPLER)
uniform usampler2D combinedSamplersU[];

#define TEX2D(id) combinedSamplers[nonuniformEXT(id)]
#define TEXU2D(id) combinedSamplersU[nonuniformEXT(id)]
#define TEXCUBE(id) envMaps[nonuniformEXT(id)]

#define INVALID_TEXTURE_ID 0xFFFFFFFFu

vec4 SampleTexture(uint id, vec2 uv) {
	if (id == INVALID_TEXTURE_ID) {
		return vec4(1.0);
	}
	return texture(TEX2D(id), uv);
}

// Exact float/normalized/depth texel read; no UV conversion or filtering.
vec4 SampleTextureFetch(uint id, ivec2 pixel, int lod) {
	if (id == INVALID_TEXTURE_ID) {
		return vec4(1.0);
	}
	return texelFetch(TEX2D(id), pixel, lod);
}

// Dimensions of a sampled 2D image at the requested mip.
ivec2 SampleTextureSize(uint id, int lod) {
	if (id == INVALID_TEXTURE_ID) {
		return ivec2(0);
	}
	return textureSize(TEX2D(id), lod);
}

uvec4 SampleTexelFetch(uint id, ivec2 uv, int lod) {
	if (id == INVALID_TEXTURE_ID) {
		return uvec4(1u);
	}
	return texelFetch(TEXU2D(id), uv, lod);
}

vec4 SampleTextureLod(uint id, vec2 uv, float lod) {
	if (id == INVALID_TEXTURE_ID) {
		return vec4(1.0);
	}
	return textureLod(TEX2D(id), uv, lod);
}

vec4 SampleTextureGrad(uint id, vec2 uv, vec2 dx, vec2 dy) {
	if (id == INVALID_TEXTURE_ID) {
		return vec4(1.0);
	}
	return textureGrad(TEX2D(id), uv, dx, dy);
}

const float TAA_BIAS_MAX_ANISO = 16.0;

vec4 SampleTextureGradTAA(uint id, vec2 uv, vec2 dx, vec2 dy) {
	if (id == INVALID_TEXTURE_ID) {
		return vec4(1.0);
	}

	vec4  taa   = getSceneData().taaMipParams;
	float totalBias = 0.0;

	if (taa.x != 0.0) {
		vec2  texSize    = vec2(SampleTextureSize(id, 0));
		float lenX       = length(dx * texSize);
		float lenY       = length(dy * texSize);
		float rhoMajor   = max(lenX, lenY);
		float rhoMinor   = min(lenX, lenY);
		float anisoRatio = clamp(rhoMajor / max(rhoMinor, 1e-6), 1.0, TAA_BIAS_MAX_ANISO);
		float lod        = log2(max(rhoMajor / anisoRatio, 1e-6));
		float fade       = 1.0 - saturate((lod - taa.y) * taa.z);
		totalBias        = taa.x * fade;
	}

	float scale = exp2(totalBias);
	return textureGrad(TEX2D(id), uv, dx * scale, dy * scale);
}

vec4 SampleTextureBiasTAA(uint id, vec2 uv) {
	if (id == INVALID_TEXTURE_ID) {
		return vec4(1.0);
	}
#if defined(GL_FRAGMENT_SHADER) || defined(FRAGMENT_SHADER)
	vec4  taa  = getSceneData().taaMipParams;
	float lod  = textureQueryLod(TEX2D(id), uv).y;
	float fade = 1.0 - saturate((lod - taa.y) * taa.z);
	return texture(TEX2D(id), uv, taa.x * fade);
#else
	return textureLod(TEX2D(id), uv, 0.0);
#endif
}

vec4 SampleCube(uint id, vec3 dir) {
	if (id == INVALID_TEXTURE_ID) {
		return vec4(0.0);
	}
	return texture(TEXCUBE(id), dir);
}

vec4 SampleCubeLod(uint id, vec3 dir, float lod) {
	if (id == INVALID_TEXTURE_ID) {
		return vec4(0.0);
	}
	return textureLod(TEXCUBE(id), dir, lod);
}

int SampleCubeQueryLevels(uint id) {
	if (id == INVALID_TEXTURE_ID) {
		return 0;
	}
	return textureQueryLevels(TEXCUBE(id));
}

vec4 SampleTextureBias(uint id, vec2 uv, float bias) {
	if (id == INVALID_TEXTURE_ID) {
		return vec4(1.0);
	}
// Only the fragment path is used, allows compilation in compute shader
#if defined(GL_FRAGMENT_SHADER) || defined(FRAGMENT_SHADER)
	return texture(TEX2D(id), uv, bias);
#else
	return textureLod(TEX2D(id), uv, 0.0);
#endif
}

const uint  HILBERT_LUT_MASK   = 63u;
const uint  R2_TEMPORAL_STRIDE = 2514u;
const uvec2 R2_ALPHA_FIXED     = uvec2(3242174889u, 2447445414u);
const uint  R2_HALF_FIXED      = 0x80000000u;

vec2 SpatioTemporalNoise(ivec2 pixCoord, uint texId, uint noiseIndex) {
	ivec2 lutCoord = ivec2(uvec2(pixCoord) & uvec2(HILBERT_LUT_MASK));
	uint  index    = SampleTexelFetch(texId, lutCoord, 0).r;
	index += R2_TEMPORAL_STRIDE * noiseIndex;

	uvec2 fixedPoint = uvec2(index) * R2_ALPHA_FIXED + uvec2(R2_HALF_FIXED);
	return vec2(fixedPoint >> 8u) * (1.0 / 16777216.0);
}

const uint  STBN_TILE_SIZE     = 128u;
const uint  STBN_FRAME_COUNT   = 64u;
const uint  STBN_TILES_PER_ROW = 8u;
const float STBN_UNORM8_SCALE  = 255.0 / 256.0;
const float STBN_UNORM8_CENTER = 0.5 / 256.0;

// 1024x1024 RG8 atlas, 8x8 grid of 128x128 slices, slice = frame % 64, row-major.
vec2 ShadowSTBN(ivec2 pixCoord, uint texId, uint frameIndex) {
	uint  slice      = frameIndex % STBN_FRAME_COUNT;
	ivec2 tileOrigin = ivec2(slice % STBN_TILES_PER_ROW, slice / STBN_TILES_PER_ROW) * int(STBN_TILE_SIZE);
	ivec2 localCoord = ivec2(uvec2(pixCoord) & uvec2(STBN_TILE_SIZE - 1u));
	vec2  value      = SampleTextureFetch(texId, tileOrigin + localCoord, 0).rg;
	return value * STBN_UNORM8_SCALE + STBN_UNORM8_CENTER;
}

#endif // TEXTURES_GLSL
