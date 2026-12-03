#include "pch.h"

#include "Celestial.h"
#include "../../common/ResourceTypes.h"

namespace
{
	float SmoothStep(float edge0, float edge1, float value)
	{
		float t = glm::clamp((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
		return t * t * (3.0f - 2.0f * t);
	}

	glm::vec3 NormalizeToUnitLuminance(glm::vec3 tint)
	{
		tint = glm::max(tint, glm::vec3(0.0f));
		float luminance = glm::dot(tint, glm::vec3(0.2126f, 0.7152f, 0.0722f));
		return luminance > 1e-6f ? tint / luminance : glm::vec3(1.0f);
	}

	glm::vec3 CelestialDirection(
		const glm::vec3& equatorMeridian,
		const glm::vec3& west,
		const glm::vec3& pole,
		float hourAngle,
		float declination)
	{
		glm::vec3 equatorPoint =
			std::cos(hourAngle) * equatorMeridian +
			std::sin(hourAngle) * west;

		return glm::normalize(
			std::cos(declination) * equatorPoint +
			std::sin(declination) * pole);
	}

	// Krisciunas & Schaefer 1991, relative to full moon.
	float LunarPhaseFactor(float phaseAngleDegrees)
	{
		float phase = std::abs(phaseAngleDegrees);
		float phaseSq = phase * phase;
		float magnitudeDelta = 0.026f * phase + 4.0e-9f * phaseSq * phaseSq;
		return std::pow(10.0f, -0.4f * magnitudeDelta);
	}
}

void UpdateCelestialLighting(SceneInfo& scene, const CelestialSettings& settings)
{
	const glm::vec3 up(0.0f, 1.0f, 0.0f);

	glm::vec3 north = glm::normalize(
		settings.northDirection - up * glm::dot(settings.northDirection, up));
	glm::vec3 west = -glm::cross(north, up);

	float latitude = glm::radians(settings.latitudeDegrees);
	glm::vec3 pole = std::cos(latitude) * north + std::sin(latitude) * up;
	glm::vec3 equatorMeridian = std::cos(latitude) * up - std::sin(latitude) * north;

	float sunHourAngle = glm::radians((settings.timeOfDayHours - 12.0f) * 15.0f);
	float sunDeclination = glm::radians(settings.sunDeclinationDegrees);
	glm::vec3 sunDirection = CelestialDirection(
		equatorMeridian, west, pole, sunHourAngle, sunDeclination);

	float elongation = glm::radians(settings.lunarElongationDegrees);
	float moonHourAngle = sunHourAngle - elongation;
	float moonDeclination = sunDeclination * std::cos(elongation);
	glm::vec3 moonDirection = CelestialDirection(
		equatorMeridian, west, pole, moonHourAngle, moonDeclination);

	float separation = std::acos(glm::clamp(glm::dot(sunDirection, moonDirection), -1.0f, 1.0f));
	float phaseAngleDegrees = 180.0f - glm::degrees(separation);
	float moonIlluminance = settings.fullMoonIlluminanceLux * LunarPhaseFactor(phaseAngleDegrees);

	float sunElevationDegrees = glm::degrees(std::asin(glm::clamp(sunDirection.y, -1.0f, 1.0f)));

	glm::vec3 sunTint = NormalizeToUnitLuminance(settings.sunTint);
	glm::vec3 moonTint = NormalizeToUnitLuminance(settings.moonTint);

	if (sunElevationDegrees < settings.handoffElevationDegrees)
	{
		float moonFade = SmoothStep(
			settings.handoffElevationDegrees,
			settings.handoffElevationDegrees - settings.moonFadeRangeDegrees,
			sunElevationDegrees);

		scene.sunlightDirection = glm::vec4(moonDirection, 0.0f);
		scene.sunlightColor = glm::vec4(moonTint, moonIlluminance * moonFade);
	}
	else
	{
		scene.sunlightDirection = glm::vec4(sunDirection, 0.0f);
		scene.sunlightColor = glm::vec4(sunTint, settings.sunIlluminanceLux);
	}

	bool moonSkyActive = sunElevationDegrees < settings.moonSkyMaxSunElevationDegrees;
	bool starsActive = sunElevationDegrees < settings.starsMaxSunElevationDegrees;

	scene.celestialSunDirection = glm::vec4(sunDirection, settings.moonDiscExposureTarget);
	scene.celestialSunColor = glm::vec4(sunTint, settings.sunIlluminanceLux);
	scene.moonDirection = glm::vec4(moonDirection, settings.moonAngularRadius);
	scene.moonColor = glm::vec4(moonTint, moonSkyActive ? moonIlluminance : 0.0f);

	scene.nightSky = glm::vec4(
		settings.fullMoonIlluminanceLux,
		settings.airglowRadiance,
		starsActive ? settings.starBrightness : 0.0f,
		settings.starMagnitudeLimit);

	glm::vec3 celestialX =
		std::cos(sunHourAngle) * equatorMeridian +
		std::sin(sunHourAngle) * west;

	glm::vec3 celestialY =
		-std::sin(sunHourAngle) * equatorMeridian +
		std::cos(sunHourAngle) * west;

	scene.worldToCelestial = glm::mat4(glm::transpose(glm::mat3(celestialX, celestialY, pole)));

	scene.celestialTextures.x = settings.moonAlbedoTextureID;
}