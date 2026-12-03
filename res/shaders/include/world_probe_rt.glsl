#ifndef WORLD_PROBE_RT_GLSL
#define WORLD_PROBE_RT_GLSL

#include "rt_core.glsl"

struct WPShadedHit
{
	vec2  bary;
	float distance;
	uint  instanceID;
	uint  primID;
	bool  hit;
	bool  backface;
};

// Double-sided geometry has no inside: a winding back face is a valid surface seen from its other side.
// Classifying it as backface marks probes behind foliage cards as inside and relocates them through the card.
bool wpIsDoubleSided(uint instanceID)
{
	return (getInstanceInputBuffer().instanceInputs[instanceID].flags & DOUBLE_SIDED) != 0u;
}

WPShadedHit wpTraceShaded(vec3 origin, vec3 direction, float tMin, float tMax)
{
	WPShadedHit h;
	h.bary       = vec2(0.0);
	h.distance   = tMax;
	h.instanceID = 0u;
	h.primID     = 0u;
	h.hit        = false;
	h.backface   = false;

	if (tMax <= tMin) return h;

	rayQueryEXT q;

	rayQueryInitializeEXT(q, sceneTLAS, gl_RayFlagsOpaqueEXT,
		RT_MASK_OPAQUE | RT_MASK_ALPHA_TESTED, origin, tMin, direction, tMax);

	while (rayQueryProceedEXT(q)) {}

	h.hit = rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT;

	if (h.hit)
	{
		h.distance   = rayQueryGetIntersectionTEXT(q, true);
		h.instanceID = rayQueryGetIntersectionInstanceCustomIndexEXT(q, true);
		h.primID     = rayQueryGetIntersectionPrimitiveIndexEXT(q, true);
		h.bary       = rayQueryGetIntersectionBarycentricsEXT(q, true);
		h.backface   =
			!rayQueryGetIntersectionFrontFaceEXT(q, true) &&
			!wpIsDoubleSided(h.instanceID);
	}

	return h;
}

struct WPHit { float distance; bool hit; bool backface; };

WPHit wpTrace(vec3 origin, vec3 direction, float tMin, float tMax)
{
	WPHit h = WPHit(tMax, false, false);
	if (tMax <= tMin) return h;
	rayQueryEXT q;

	rayQueryInitializeEXT(q, sceneTLAS, gl_RayFlagsOpaqueEXT,
		RT_MASK_OPAQUE | RT_MASK_ALPHA_TESTED, origin, tMin, direction, tMax);

	while (rayQueryProceedEXT(q)) {}

	h.hit = rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT;
	if (h.hit)
	{
		h.distance = rayQueryGetIntersectionTEXT(q, true);
		h.backface =
			!rayQueryGetIntersectionFrontFaceEXT(q, true) &&
			!wpIsDoubleSided(rayQueryGetIntersectionInstanceCustomIndexEXT(q, true));
	}
	return h;
}

#endif
