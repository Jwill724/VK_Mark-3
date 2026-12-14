#ifndef RT_GEOMETRY_GLSL
#define RT_GEOMETRY_GLSL

#extension GL_GOOGLE_include_directive : require

#include "rt_core.glsl"

struct HitSurface
{
	vec3  position;
	vec3  normal;
	vec3  geoNormal;
	vec3  albedo;
	vec3  emissive;
	float roughness;
	float metallic;
	bool  frontFace;
	Material mat;
};

void rtFetchIndices(Mesh mesh, uint primID, out int i0, out int i1, out int i2)
{
	IndexBuffer ib = getIndexBuffer();
	uint base = mesh.firstIndex + primID * 3u;

	i0 = int(ib.indices[base + 0u] + mesh.vertexOffset);
	i1 = int(ib.indices[base + 1u] + mesh.vertexOffset);
	i2 = int(ib.indices[base + 2u] + mesh.vertexOffset);
}

bool rtAlphaTestPasses(uint instanceID, uint primID, vec2 bary, float mipBias)
{
	InstanceInput inst = getInstanceInputBuffer().instanceInputs[instanceID];
	if ((inst.flags & ALPHA_TESTED) == 0u) return true;

	Mesh mesh = getMeshBuffer().meshes[rtBlasMeshID(inst)];
	Material mat = getMaterialBuffer().materials[inst.materialID];

	int idx[3];
	rtFetchIndices(mesh, primID, idx[0], idx[1], idx[2]);

	VertexBuffer vb = getVertexBuffer();
	vec2 uv0 = unpackUV(vb.vertices[idx[0]].uvX, vb.vertices[idx[0]].uvY);
	vec2 uv1 = unpackUV(vb.vertices[idx[1]].uvX, vb.vertices[idx[1]].uvY);
	vec2 uv2 = unpackUV(vb.vertices[idx[2]].uvX, vb.vertices[idx[2]].uvY);

	float w = 1.0 - bary.x - bary.y;
	vec2 uv = uv0 * w + uv1 * bary.x + uv2 * bary.y;

	float a = SampleTextureLod(mat.albedoID, uv, mipBias).a * mat.colorFactor.a;
	return a >= mat.alphaCutoff;
}

const float RT_ALPHA_MIN_COS = 0.1;

// Alpha test with the mip picked from the receiver pixel footprint projected onto
// the hit triangle. Sun rays are parallel, so the footprint does not grow with t.
bool rtAlphaTestPassesFootprint(uint instanceID, uint primID, vec2 bary, vec3 rayDir, float footprintWS)
{
	InstanceInput inst = getInstanceInputBuffer().instanceInputs[instanceID];
	if ((inst.flags & ALPHA_TESTED) == 0u) return true;

	Mesh mesh = getMeshBuffer().meshes[rtBlasMeshID(inst)];
	Material mat = getMaterialBuffer().materials[inst.materialID];

	if (mat.albedoID == INVALID_TEXTURE_ID)
		return mat.colorFactor.a >= mat.alphaCutoff;

	int idx[3];
	rtFetchIndices(mesh, primID, idx[0], idx[1], idx[2]);

	VertexBuffer vb = getVertexBuffer();
	vec2 uv0 = unpackUV(vb.vertices[idx[0]].uvX, vb.vertices[idx[0]].uvY);
	vec2 uv1 = unpackUV(vb.vertices[idx[1]].uvX, vb.vertices[idx[1]].uvY);
	vec2 uv2 = unpackUV(vb.vertices[idx[2]].uvX, vb.vertices[idx[2]].uvY);

	mat3 modelBasis = mat3(getInstanceTransform(inst));
	vec3 edgeWorld1 = modelBasis * (vb.vertices[idx[1]].position - vb.vertices[idx[0]].position);
	vec3 edgeWorld2 = modelBasis * (vb.vertices[idx[2]].position - vb.vertices[idx[0]].position);

	vec3  faceCross  = cross(edgeWorld1, edgeWorld2);
	float worldArea2 = max(length(faceCross), 1e-12);

	vec2  uvEdge1     = uv1 - uv0;
	vec2  uvEdge2     = uv2 - uv0;
	vec2  textureDims = vec2(textureSize(TEX2D(mat.albedoID), 0));
	float texelArea2  = abs(uvEdge1.x * uvEdge2.y - uvEdge1.y * uvEdge2.x) * textureDims.x * textureDims.y;

	float cosToRay        = max(abs(dot(faceCross, rayDir)) / worldArea2, RT_ALPHA_MIN_COS);
	float texelsPerMeter  = sqrt(texelArea2 / worldArea2);
	float footprintTexels = footprintWS * texelsPerMeter * inversesqrt(cosToRay);

	float lod = log2(max(footprintTexels, 1.0));

	float w = 1.0 - bary.x - bary.y;
	vec2 uv = uv0 * w + uv1 * bary.x + uv2 * bary.y;

	float alpha = SampleTextureLod(mat.albedoID, uv, lod).a * mat.colorFactor.a;
	return alpha >= mat.alphaCutoff;
}

HitSurface rtUnpackHit(
	uint instanceID, uint primID, vec2 bary,
	float t, vec3 origin, vec3 dir, float mipBias)
{
	InstanceInput inst = getInstanceInputBuffer().instanceInputs[instanceID];
	Mesh mesh = getMeshBuffer().meshes[rtBlasMeshID(inst)];
	Material mat = getMaterialBuffer().materials[inst.materialID];

	int idx[3];
	rtFetchIndices(mesh, primID, idx[0], idx[1], idx[2]);

	vec2 uv[3];
	vec4 col[3];
	vec3 nOS[3];
	vec3 tOS[3];
	float hand[3];
	vec3 pos[3];

	for (int k = 0; k < 3; ++k)
		unpackVertex(idx[k], uv[k], col[k], nOS[k], tOS[k], hand[k], pos[k]);

	float w = 1.0 - bary.x - bary.y;
	vec2 hitUV = uv[0] * w + uv[1] * bary.x + uv[2] * bary.y;
	vec3 nLocal = normalize(nOS[0] * w + nOS[1] * bary.x + nOS[2] * bary.y);

	mat4 model      = getInstanceTransform(inst);
	mat3 modelBasis = mat3(model);

	vec3 worldNormal = normalize(modelBasis * nLocal);

	vec3  faceNormal  = cross(modelBasis * (pos[1] - pos[0]), modelBasis * (pos[2] - pos[0]));
	float faceLength2 = dot(faceNormal, faceNormal);

	faceNormal = faceLength2 > 1e-20 ? faceNormal * inversesqrt(faceLength2) : worldNormal;

	if (dot(faceNormal, worldNormal) < 0.0)
		faceNormal = -faceNormal;

	HitSurface s;
	s.position  = origin + dir * t;
	s.geoNormal = faceNormal;
	s.frontFace = dot(faceNormal, dir) < 0.0;
	s.normal    = s.frontFace ? worldNormal : -worldNormal;

	s.albedo = SampleTextureLod(mat.albedoID, hitUV, mipBias).rgb * mat.colorFactor.rgb;

	vec3 mr = SampleTextureLod(mat.metalRoughnessID, hitUV, mipBias).rgb;
	s.metallic  = mr.b * mat.metalRoughFactors.x;
	s.roughness = mr.g * mat.metalRoughFactors.y;

	s.emissive = SampleTextureLod(mat.emissiveID, hitUV, mipBias).rgb
			   * mat.emissiveColor * mat.emissiveStrength;

	s.mat = mat;

	return s;
}

#endif