#ifndef GI_SHADOW_GLSL
#define GI_SHADOW_GLSL

#extension GL_GOOGLE_include_directive : require

#include "common.glsl"

// A tile traced under a sun direction further than ~0.8 degrees from the current one answers
// for the old sun; it is rejected so the caller traces until the tile is refreshed.
const float GI_SHADOW_STALE_COSINE = 0.9999;

float giShadowFetchOccluder(uint mapID, ivec2 texel)
{
	return SampleTextureFetch(mapID, texel, 0).r;
}

vec3 giShadowToLightSpace(
	vec3 worldPosition,
	vec4 originWS,
	vec4 tangentWS,
	vec4 bitangentWS,
	vec4 directionWS)
{
	vec3 offsetFromOrigin = worldPosition - originWS.xyz;
 
	return vec3(
		dot(offsetFromOrigin, tangentWS.xyz),
		dot(offsetFromOrigin, bitangentWS.xyz),
		dot(offsetFromOrigin, directionWS.xyz));
}
 
int giShadowWrapTile(int tileCoord)
{
	int tilesPerAxis = int(GI_SHADOW_TILES_PER_AXIS);
	int wrapped = tileCoord % tilesPerAxis;
	return wrapped < 0 ? wrapped + tilesPerAxis : wrapped;
}
 
vec3 giShadowFacingNormal(vec3 geometricNormal, vec3 rayDirection)
{
	return dot(geometricNormal, rayDirection) > 0.0
		? -geometricNormal
		: geometricNormal;
}
 
// Returns sun visibility in [0, 1], or -1.0 when no valid, current tile covers this point.
float giShadowVisibility(vec3 worldPosition, vec3 facingNormal, vec3 directionToLight)
{
	if (scene.giShadow.params.w == 0.0)
	{
		return -1.0;
	}
 
	float tileWorldSize  = scene.giShadow.params.x;
	float texelWorldSize = scene.giShadow.params.y;
 
	float normalDotLight = clamp(dot(facingNormal, directionToLight), 0.0, 1.0);
 
	float normalOffset =
		texelWorldSize *
		scene.giShadow.bias.x *
		(0.5 + 0.5 * (1.0 - normalDotLight));
 
	vec3 biasedPosition = worldPosition + facingNormal * normalOffset;
 
	vec3 currentLightSpace = giShadowToLightSpace(
		biasedPosition,
		scene.giShadow.originWS,
		scene.giShadow.tangentWS,
		scene.giShadow.bitangentWS,
		scene.giShadow.directionWS);
 
	ivec2 absoluteTile = ivec2(floor(currentLightSpace.xy / tileWorldSize));
 
	float coverageTolerance = texelWorldSize * scene.giShadow.bias.z;
 
	ivec2        slotCoord      = ivec2(0);
	GIShadowTile tile;
	vec3         tileLightSpace = vec3(0.0);
	vec2         tileLocal      = vec2(0.0);
	bool         bCovered       = false;
 
	// Tiles keep the light basis they were traced with. Near a tile border the current basis
	// can pick the neighbouring slot; the tile's own coordinates say which one to retry.
	for (int attempt = 0; attempt < 2 && !bCovered; ++attempt)
	{
		slotCoord = ivec2(
			giShadowWrapTile(absoluteTile.x),
			giShadowWrapTile(absoluteTile.y));
 
		uint slotIndex = uint(slotCoord.y) * GI_SHADOW_TILES_PER_AXIS + uint(slotCoord.x);
 
		tile = scene.giShadow.tiles[slotIndex];
 
		if (tile.originWS.w == 0.0)
		{
			return -1.0;
		}

		if (dot(tile.directionWS.xyz, directionToLight) < GI_SHADOW_STALE_COSINE)
		{
			return -1.0;
		}

		tileLightSpace = giShadowToLightSpace(
			biasedPosition,
			tile.originWS,
			tile.tangentWS,
			tile.bitangentWS,
			tile.directionWS);
 
		tileLocal = tileLightSpace.xy - vec2(tile.tangentWS.w, tile.bitangentWS.w);
 
		bCovered =
			all(greaterThanEqual(tileLocal, vec2(-coverageTolerance))) &&
			all(lessThanEqual(tileLocal, vec2(tileWorldSize + coverageTolerance)));
 
		absoluteTile += ivec2(floor(tileLocal / tileWorldSize));
	}
 
	if (!bCovered)
	{
		return -1.0;
	}
 
	float lastTexel = float(GI_SHADOW_TILE_RES - 1u);
 
	vec2 texelPosition = clamp(
		tileLocal / texelWorldSize - 0.5,
		vec2(0.0),
		vec2(lastTexel));
 
	ivec2 baseTexel = min(
		ivec2(floor(texelPosition)),
		ivec2(int(GI_SHADOW_TILE_RES) - 2));
 
	vec2 bilinearWeight = texelPosition - vec2(baseTexel);
 
	float slopeTangent =
		sqrt(max(1.0 - normalDotLight * normalDotLight, 0.0)) /
		max(normalDotLight, 0.05);
 
	float depthBias =
		texelWorldSize *
		(scene.giShadow.bias.y + min(slopeTangent, scene.giShadow.bias.w));
 
	float receiverHeight = tileLightSpace.z + depthBias;
 
	ivec2 atlasTexel = slotCoord * int(GI_SHADOW_TILE_RES) + baseTexel;
	uint  mapID      = scene.renderTargetIDs.giShadowMapID;
 
	float lit00 = giShadowFetchOccluder(mapID, atlasTexel)               > receiverHeight ? 0.0 : 1.0;
	float lit10 = giShadowFetchOccluder(mapID, atlasTexel + ivec2(1, 0)) > receiverHeight ? 0.0 : 1.0;
	float lit01 = giShadowFetchOccluder(mapID, atlasTexel + ivec2(0, 1)) > receiverHeight ? 0.0 : 1.0;
	float lit11 = giShadowFetchOccluder(mapID, atlasTexel + ivec2(1, 1)) > receiverHeight ? 0.0 : 1.0;
 
	return mix(
		mix(lit00, lit10, bilinearWeight.x),
		mix(lit01, lit11, bilinearWeight.x),
		bilinearWeight.y);
}
 
// ============
// Debug views
// ============
 
const uint GI_SHADOW_DEBUG_OFF        = 0u;
const uint GI_SHADOW_DEBUG_VISIBILITY = 1u;
const uint GI_SHADOW_DEBUG_TILES      = 2u;
const uint GI_SHADOW_DEBUG_COMPARE    = 3u;
 
int giShadowDebugSlot(vec3 worldPosition)
{
	vec3 lightSpace = giShadowToLightSpace(
		worldPosition,
		scene.giShadow.originWS,
		scene.giShadow.tangentWS,
		scene.giShadow.bitangentWS,
		scene.giShadow.directionWS);
 
	ivec2 absoluteTile = ivec2(floor(lightSpace.xy / scene.giShadow.params.x));
 
	return
		giShadowWrapTile(absoluteTile.y) * int(GI_SHADOW_TILES_PER_AXIS) +
		giShadowWrapTile(absoluteTile.x);
}
 
vec3 giShadowDebugHue(float hue)
{
	vec3 channels = abs(fract(hue + vec3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0;
	return clamp(channels, vec3(0.0), vec3(1.0));
}
 
// VISIBILITY: white lit, black shadowed, magenta = no valid or stale tile (fallback ray).
// TILES:      visibility tinted per atlas slot; shows the toroidal window and pending tiles.
// COMPARE:    against the primary sun shadow. Red = map darker, green = map brighter.
// Surfaces facing away from the light are dark grey in every mode.
vec3 giShadowDebugColor(
	uint  mode,
	vec3  worldPosition,
	vec3  facingNormal,
	vec3  directionToLight,
	float primaryShadow)
{
	const vec3 fallbackColor = vec3(1.0, 0.0, 1.0);
 
	if (dot(facingNormal, directionToLight) <= 0.0)
	{
		return vec3(0.05);
	}
 
	float sunVisibility = giShadowVisibility(worldPosition, facingNormal, directionToLight);
 
	if (mode == GI_SHADOW_DEBUG_COMPARE)
	{
		if (sunVisibility < 0.0)
		{
			return fallbackColor * 0.25;
		}
 
		float difference = sunVisibility - clamp(primaryShadow, 0.0, 1.0);
 
		return
			vec3(max(-difference, 0.0), max(difference, 0.0), 0.0) +
			vec3(0.15 * sunVisibility);
	}
 
	if (sunVisibility < 0.0)
	{
		return fallbackColor;
	}
 
	if (mode == GI_SHADOW_DEBUG_TILES)
	{
		float slotHue = float(giShadowDebugSlot(worldPosition)) / float(GI_SHADOW_TILE_COUNT);
		return giShadowDebugHue(slotHue) * (0.2 + 0.8 * sunVisibility);
	}
 
	return vec3(sunVisibility);
}
 
#endif