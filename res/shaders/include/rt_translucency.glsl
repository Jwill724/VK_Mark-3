#ifndef RT_TRANSLUCENCY_GLSL
#define RT_TRANSLUCENCY_GLSL

#extension GL_GOOGLE_include_directive : require

#include "rt_geometry.glsl"
#include "pbr.glsl"

// Transmittance through RT_MASK_TRANSMISSIVE surfaces (every transparent instance). Opaque and
// alpha-tested occlusion stay with the caller; this only tints.

const float RT_TRANSLUCENCY_MIP_BIAS       = 1.0;
const float RT_TRANSLUCENCY_MIN_THROUGHPUT = 1e-3;

bool rtIsTranslucentInstance(InstanceInput inst)
{
	return (inst.flags & (TRANSMISSIVE | PASS_TRANSPARENT)) != 0u;
}

vec3 rtVolumeAttenuation(Material mat, float thicknessWS)
{
	if (mat.attenuationDistance <= 0.0 || thicknessWS <= 0.0)
		return vec3(1.0);

	return pow(
		max(mat.attenuationColor, vec3(1e-4)),
		vec3(thicknessWS / mat.attenuationDistance));
}

// One interface. Closed single-sided volumes tint once, on entry (the thickness map covers the whole
// path); thin or double-sided sheets tint at every crossing.
vec3 rtTranslucentSurfaceTransmittance(uint instanceID, uint primID, vec2 bary, vec3 rayDirection)
{
	InstanceInput inst = getInstanceInputBuffer().instanceInputs[instanceID];
	Mesh mesh = getMeshBuffer().meshes[rtBlasMeshID(inst)];
	Material mat = getMaterialBuffer().materials[inst.materialID];

	int indices[3];
	rtFetchIndices(mesh, primID, indices[0], indices[1], indices[2]);

	vec2  vertexUV[3];
	vec4  vertexColor[3];
	vec3  vertexNormal[3];
	vec3  vertexTangent[3];
	float vertexHandedness[3];
	vec3  vertexPosition[3];

	for (int corner = 0; corner < 3; ++corner)
	{
		unpackVertex(
			indices[corner],
			vertexUV[corner],
			vertexColor[corner],
			vertexNormal[corner],
			vertexTangent[corner],
			vertexHandedness[corner],
			vertexPosition[corner]);
	}

	float baryW = 1.0 - bary.x - bary.y;

	vec2 hitUV       = vertexUV[0] * baryW + vertexUV[1] * bary.x + vertexUV[2] * bary.y;
	vec3 hitColor    = vertexColor[0].rgb * baryW + vertexColor[1].rgb * bary.x + vertexColor[2].rgb * bary.y;
	vec3 normalLocal = vertexNormal[0] * baryW + vertexNormal[1] * bary.x + vertexNormal[2] * bary.y;

	mat4 model    = getInstanceTransform(inst);
	vec3 normalWS = normalize(mat3(model) * normalLocal);

	bool entering    = dot(normalWS, rayDirection) < 0.0;
	bool doubleSided = (inst.flags & DOUBLE_SIDED) != 0u;
	bool isVolume    = mat.thicknessFactor > 0.0 && !doubleSided;

	if (isVolume && !entering)
		return vec3(1.0);

	vec4  base  = SampleTextureLod(mat.albedoID, hitUV, RT_TRANSLUCENCY_MIP_BIAS) * mat.colorFactor;
	float alpha = clamp(base.a, 0.0, 1.0);

	float transmission = 0.0;
	if (mat.shadingModel == SHADING_MODEL_TRANSMISSION)
	{
		transmission = clamp(
			mat.transmissionFactor *
			SampleTextureLod(mat.transmissionID, hitUV, RT_TRANSLUCENCY_MIP_BIAS).r,
			0.0, 1.0);
	}

	float worldScale = sqrt(max(
		dot(model[0].xyz, model[0].xyz),
		max(dot(model[1].xyz, model[1].xyz), dot(model[2].xyz, model[2].xyz))));

	float thicknessWS =
		mat.thicknessFactor *
		SampleTextureLod(mat.thicknessID, hitUV, RT_TRANSLUCENCY_MIP_BIAS).g *
		worldScale;

	float interfaceF0 = DielectricF0(mat.ior, mat.specularFactor);

	vec3 throughSurface =
		transmission *
		base.rgb * hitColor *
		rtVolumeAttenuation(mat, thicknessWS) *
		(1.0 - interfaceF0);

	return vec3(1.0 - alpha) + alpha * throughSurface;
}

vec3 rtTranslucentTransmittance(vec3 origin, vec3 direction, float tMin, float tMax)
{
	vec3 transmittance = vec3(1.0);

	if (tMax <= tMin) return transmittance;

	rayQueryEXT rayQuery;
	rayQueryInitializeEXT(rayQuery, sceneTLAS,
		gl_RayFlagsNoneEXT,
		RT_MASK_TRANSMISSIVE,
		origin, tMin, direction, tMax);

	while (rayQueryProceedEXT(rayQuery))
	{
		if (rayQueryGetIntersectionTypeEXT(rayQuery, false) != gl_RayQueryCandidateIntersectionTriangleEXT)
			continue;

		transmittance *= rtTranslucentSurfaceTransmittance(
			rayQueryGetIntersectionInstanceCustomIndexEXT(rayQuery, false),
			rayQueryGetIntersectionPrimitiveIndexEXT(rayQuery, false),
			rayQueryGetIntersectionBarycentricsEXT(rayQuery, false),
			direction);

		if (max(transmittance.r, max(transmittance.g, transmittance.b)) < RT_TRANSLUCENCY_MIN_THROUGHPUT)
		{
			transmittance = vec3(0.0);
			rayQueryTerminateEXT(rayQuery);
		}
	}

	return transmittance;
}

// Sun visibility through everything in one traversal: the first opaque or passing alpha-tested hit ends
// it at zero, translucent hits multiply their tint. Same flags as rtShadowFirstHit; translucent
// instances carry FACING_CULL_DISABLE, so back-face culling only applies to the opaque casters.
vec3 rtSunVisibilityTranslucent(vec3 origin, vec3 direction, float tMin, float tMax, float mipBias, bool includeTranslucent)
{
	uint mask = RT_MASK_SHADOW_CASTERS | (includeTranslucent ? RT_MASK_TRANSMISSIVE : 0u);

	vec3 transmittance = vec3(1.0);

	rayQueryEXT rayQuery;
	rayQueryInitializeEXT(rayQuery, sceneTLAS,
		gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsCullBackFacingTrianglesEXT,
		mask, origin, tMin, direction, tMax);

	while (rayQueryProceedEXT(rayQuery))
	{
		if (rayQueryGetIntersectionTypeEXT(rayQuery, false) != gl_RayQueryCandidateIntersectionTriangleEXT)
			continue;

		uint instanceID = rayQueryGetIntersectionInstanceCustomIndexEXT(rayQuery, false);
		uint primID     = rayQueryGetIntersectionPrimitiveIndexEXT(rayQuery, false);
		vec2 bary       = rayQueryGetIntersectionBarycentricsEXT(rayQuery, false);

		if (rtIsTranslucentInstance(getInstanceInputBuffer().instanceInputs[instanceID]))
		{
			transmittance *= rtTranslucentSurfaceTransmittance(instanceID, primID, bary, direction);

			if (max(transmittance.r, max(transmittance.g, transmittance.b)) < RT_TRANSLUCENCY_MIN_THROUGHPUT)
			{
				rayQueryConfirmIntersectionEXT(rayQuery);
				rayQueryTerminateEXT(rayQuery);
			}

			continue;
		}

		if (rtAlphaTestPasses(instanceID, primID, bary, mipBias))
			rayQueryConfirmIntersectionEXT(rayQuery);
	}

	if (rayQueryGetIntersectionTypeEXT(rayQuery, true) != gl_RayQueryCommittedIntersectionNoneEXT)
		return vec3(0.0);

	return transmittance;
}

#endif
