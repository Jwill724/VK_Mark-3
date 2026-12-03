#pragma once

#include "LightUnits.h"
#include <glm/glm.hpp>

struct SceneInfo;

struct CelestialSettings
{
	glm::vec3 northDirection = glm::vec3(0.0f, 0.0f, -1.0f);
	glm::vec3 sunTint = glm::vec3(1.0f);
	glm::vec3 moonTint = glm::vec3(1.0f, 0.97f, 0.92f);

	float timeOfDayHours = 12.0f;
	float dayCycleHoursPerSecond = 0.0f;
	float latitudeDegrees = 45.0f;
	float sunDeclinationDegrees = 0.0f;
	float lunarElongationDegrees = 180.0f;

	float sunIlluminanceLux = LightUnits::SUN_NOON_CLEAR;
	float fullMoonIlluminanceLux = LightUnits::MOON_FULL;
	float moonAngularRadius = LightUnits::MOON_ANGULAR_RADIUS;
	float moonDiscExposureTarget = 0.8f;

	float handoffElevationDegrees = -2.0f;
	float moonFadeRangeDegrees = 6.0f;
	float moonSkyMaxSunElevationDegrees = 15.0f;
	float starsMaxSunElevationDegrees = 5.0f;

	float airglowRadiance = LightUnits::NIGHT_AIRGLOW_RADIANCE;
	float starBrightness = 1.0f;
	float starMagnitudeLimit = 6.5f;

	uint32_t moonAlbedoTextureID = UINT32_MAX;
};

void UpdateCelestialLighting(SceneInfo& scene, const CelestialSettings& settings);