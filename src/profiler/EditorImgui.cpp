#include "pch.h"

#include "EditorImgui.h"
#include <algorithm>

#include "input/Camera.h"
#include "renderer/scene/World.h"
#include "renderer/scene/Scene.h"
#include "renderer/Renderer.h"
#include "renderer/backend/Device.h"
#include "renderer/backend/Swapchain.h"
#include "renderer/backend/Queue.h"
#include "ShaderEditorPanel.h"=
#include "../core/Environment.h"
#include "renderer/scene/LightingSystem.h"
#include "renderer/scene/WorldProbeTypes.h"

ImFont* Editor::s_monoFont = nullptr;

static void MyWindowFocusCallback(GLFWwindow* window, int focused)
{
	ImGui_ImplGlfw_WindowFocusCallback(window, focused);
}

namespace
{
	// =========================================================================
	// 1. Style
	// =========================================================================
	namespace Style
	{
		static const float CATEGORY_LIST_WIDTH = 130.0f;
		static const float METRIC_LABEL_WEIGHT = 0.58f;
		static const float WINDOW_PADDING = 10.0f;

		static const ImVec4 ACCENT = ImVec4(0.40f, 0.80f, 1.00f, 1.00f);
		static const ImVec4 GOOD = ImVec4(0.45f, 0.85f, 0.45f, 1.00f);
		static const ImVec4 WARN = ImVec4(1.00f, 0.75f, 0.30f, 1.00f);
		static const ImVec4 BAD = ImVec4(1.00f, 0.40f, 0.40f, 1.00f);
		static const ImVec4 MUTED = ImVec4(0.60f, 0.60f, 0.60f, 1.00f);

		static const ImVec4 ROW_ASYNC = ImVec4(0.10f, 0.24f, 0.34f, 0.55f);
		static const ImVec4 BAR_GFX = ImVec4(0.30f, 0.48f, 0.70f, 0.90f);
		static const ImVec4 BAR_ASYNC = ImVec4(0.20f, 0.60f, 0.80f, 0.90f);
	}

	// =========================================================================
	// 2. UI
	// =========================================================================
	namespace UI
	{
		struct WindowScope
		{
			bool isOpen = false;

			WindowScope(
				const char* title,
				bool* pOpen,
				ImGuiWindowFlags flags)
			{
				isOpen = ImGui::Begin(title, pOpen, flags);
			}

			~WindowScope()
			{
				ImGui::End();
			}

			explicit operator bool() const
			{
				return isOpen;
			}
		};

		struct ChildScope
		{
			bool isOpen = false;

			ChildScope(const char* id, const ImVec2& size, bool border)
			{
				isOpen = ImGui::BeginChild(id, size, border);
			}

			~ChildScope()
			{
				ImGui::EndChild();
			}

			explicit operator bool() const
			{
				return isOpen;
			}
		};

		struct TableScope
		{
			bool isOpen = false;

			TableScope(
				const char* id,
				int columnCount,
				ImGuiTableFlags flags,
				const ImVec2& outerSize = ImVec2(0.0f, 0.0f))
			{
				isOpen = ImGui::BeginTable(id, columnCount, flags, outerSize);
			}

			~TableScope()
			{
				if (isOpen) {
					ImGui::EndTable();
				}
			}

			explicit operator bool() const
			{
				return isOpen;
			}
		};

		struct IdScope
		{
			IdScope(const char* stringId)
			{
				ImGui::PushID(stringId);
			}

			IdScope(int intId)
			{
				ImGui::PushID(intId);
			}

			~IdScope()
			{
				ImGui::PopID();
			}
		};

		struct StyleVarScope
		{
			bool pushed = false;

			StyleVarScope(ImGuiStyleVar var, float v)
			{
				ImGui::PushStyleVar(var, v);
				pushed = true;
			}

			StyleVarScope(ImGuiStyleVar var, const ImVec2& v)
			{
				ImGui::PushStyleVar(var, v);
				pushed = true;
			}

			~StyleVarScope()
			{
				if (pushed) {
					ImGui::PopStyleVar();
				}
			}
		};

		struct ColorScope
		{
			ColorScope(ImGuiCol index, const ImVec4& color)
			{
				ImGui::PushStyleColor(index, color);
			}

			~ColorScope()
			{
				ImGui::PopStyleColor();
			}
		};

		struct DisabledScope
		{
			DisabledScope(bool disabled)
			{
				ImGui::BeginDisabled(disabled);
			}

			~DisabledScope()
			{
				ImGui::EndDisabled();
			}
		};

		static void separatorText(const char* text)
		{
#if IMGUI_VERSION_NUM >= 18923
			ImGui::SeparatorText(text);
#else
			ImGui::Separator();
			ImGui::TextUnformatted(text);
			ImGui::Separator();
#endif
		}

		static void textRightAligned(const char* text, const ImVec4* color)
		{
			const float available = ImGui::GetContentRegionAvail().x;
			const float textWidth = ImGui::CalcTextSize(text).x;

			if (textWidth < available) {
				ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (available - textWidth));
			}

			if (color) {
				ImGui::TextColored(*color, "%s", text);
			}
			else {
				ImGui::TextUnformatted(text);
			}
		}

		// Label on the left, value right aligned. Every read-only number in the
		// editor goes through this so columns line up across sections.
		struct MetricTable
		{
			bool isOpen = false;

			MetricTable(const char* id, float labelWeight = Style::METRIC_LABEL_WEIGHT)
			{
				isOpen = ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp);

				if (isOpen) {
					ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthStretch, labelWeight);
					ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch, 1.0f - labelWeight);
				}
			}

			~MetricTable()
			{
				if (isOpen) {
					ImGui::EndTable();
				}
			}

			explicit operator bool() const
			{
				return isOpen;
			}
		};

		static void metricImpl(const char* label, const std::string& value, const ImVec4* color)
		{
			ImGui::TableNextRow();

			ImGui::TableSetColumnIndex(0);
			ImGui::TextUnformatted(label);

			ImGui::TableSetColumnIndex(1);
			textRightAligned(value.c_str(), color);
		}

		static void metric(const char* label, const std::string& value)
		{
			metricImpl(label, value, nullptr);
		}

		static void metric(const char* label, const std::string& value, const ImVec4& color)
		{
			metricImpl(label, value, &color);
		}

		static void bar(float fraction, const char* overlay, const ImVec4& color)
		{
			if (fraction < 0.0f) fraction = 0.0f;
			if (fraction > 1.0f) fraction = 1.0f;

			ColorScope barColor(ImGuiCol_PlotHistogram, color);
			ImGui::ProgressBar(fraction, ImVec2(-1.0f, ImGui::GetTextLineHeight()), overlay);
		}

		static std::string formatCount(uint64_t count)
		{
			if (count >= 1000000ull) {
				return fmt::format("{:.2f}M", double(count) / 1e6);
			}
			if (count >= 1000ull) {
				return fmt::format("{:.1f}K", double(count) / 1e3);
			}
			return fmt::format("{}", count);
		}
	}

	// =========================================================================
	// 3. UIWidgets
	// =========================================================================
	namespace UIWidgets
	{
		static bool toggleU32(const char* label, uint32_t* valueU32)
		{
			bool valueBool = (*valueU32 != 0u);
			bool changed = ImGui::Checkbox(label, &valueBool);
			if (changed) {
				*valueU32 = valueBool ? 1u : 0u;
			}
			return changed;
		}

		static bool sliderU32(
			const char* label,
			uint32_t* valueU32,
			uint32_t minValue,
			uint32_t maxValue)
		{
			int valueInt = static_cast<int>(*valueU32);
			const int minInt = static_cast<int>(minValue);
			const int maxInt = static_cast<int>(maxValue);

			bool changed = ImGui::SliderInt(label, &valueInt, minInt, maxInt);
			if (!changed) {
				return false;
			}

			if (valueInt < minInt) valueInt = minInt;
			if (valueInt > maxInt) valueInt = maxInt;
			*valueU32 = static_cast<uint32_t>(valueInt);
			return true;
		}

		static bool comboU32(
			const char* label,
			uint32_t* valueU32,
			const char* const items[],
			int itemCount)
		{
			int current = static_cast<int>(*valueU32);

			if (!ImGui::Combo(label, &current, items, itemCount)) {
				return false;
			}

			*valueU32 = static_cast<uint32_t>(current);
			return true;
		}
	}

	// =========================================================================
	// 4. Context
	// =========================================================================
	struct UIContext
	{
		Profiler* profiler = nullptr;
		FrameStats* stats = nullptr;
		RD::RenderToggles* dbg = nullptr;
		Renderer* renderer = nullptr;
	};

	using DrawFn = void(*)(UIContext& ui);

	// One collapsible block of controls or readouts. Categories and the
	// profiler window are both just lists of these.
	struct ControlGroup
	{
		const char* label = "";
		DrawFn fn = nullptr;
		bool defaultOpen = true;
	};

	static void drawGroups(UIContext& ui, const ControlGroup* groups, int groupCount)
	{
		for (int i = 0; i < groupCount; ++i)
		{
			const ControlGroup& group = groups[i];
			if (!group.fn) continue;

			UI::IdScope id(group.label);

			const ImGuiTreeNodeFlags flags =
				group.defaultOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0;

			if (ImGui::CollapsingHeader(group.label, flags)) {
				group.fn(ui);
				ImGui::Spacing();
			}
		}
	}

	using PanelVisibleFn = bool(*)(const UIContext& ui);

	struct Panel
	{
		const char* name = "";
		DrawFn fn = nullptr;
		PanelVisibleFn isVisible = nullptr;   // null = always drawn
	};

	struct PanelRegistry
	{
		std::vector<Panel> panels;

		void addPanel(const char* name, DrawFn fn, PanelVisibleFn isVisible = nullptr)
		{
			Panel panel;
			panel.name = name;
			panel.fn = fn;
			panel.isVisible = isVisible;
			panels.push_back(panel);
		}

		void draw(UIContext& ui) const
		{
			for (const Panel& panel : panels) {
				if (!panel.fn) continue;
				if (panel.isVisible && !panel.isVisible(ui)) continue;

				UI::IdScope id(panel.name);
				panel.fn(ui);
			}
		}
	};

	// -------------------------------------------------------------------------
	// Shared reads. Nothing here writes to the profiler.
	// -------------------------------------------------------------------------
	static float passGpuMs(const PassTimingStats& stats)
	{
		return stats.gpuMsAverage.IsInitialized() ? stats.gpuMsAverage.Get() : 0.0f;
	}

	static float passCpuMs(const PassTimingStats& stats)
	{
		return stats.cpuMsAverage.IsInitialized() ? stats.cpuMsAverage.Get() : 0.0f;
	}

	// =========================================================================
	// 5. Settings groups
	// =========================================================================
	static void groupCamera(UIContext& ui)
	{
		auto& camera = World::GetScene().GetCamera();

		const auto& pos = camera.GetPosition();
		const auto& camVelo = camera.GetVelocity();

		{
			UI::MetricTable table("CameraState");
			if (table) {
				UI::metric("World Position", fmt::format("{:.2f} {:.2f} {:.2f}", pos.x, pos.y, pos.z));
				UI::metric("Velocity", fmt::format("{:.2f} {:.2f} {:.2f}", camVelo.x, camVelo.y, camVelo.z));
			}
		}

		ImGui::Spacing();

		float camSens = camera.GetSensitivity();
		if (ImGui::SliderFloat("Sensitivity##cam", &camSens, 1.0f, 100.0f, "%.0f")) {
			camera.SetSensitivity(camSens);
		}

		float camFOV = camera.GetFovY();
		if (ImGui::SliderFloat("FOV##cam", &camFOV, Camera::CAMERA_MIN_FOV, Camera::CAMERA_MAX_FOV, "%.0f")) {
			camera.SetFovY(camFOV);
		}

		float maxSpeed = camera.GetMaxSpeed();
		if (ImGui::SliderFloat("Max Speed##cam", &maxSpeed, 1.0f, 100.0f, "%.0f")) {
			camera.SetMaxSpeed(maxSpeed);
		}

		float minSpeed = camera.GetMinSpeed();
		if (ImGui::SliderFloat("Min Speed##cam", &minSpeed, 1.0f, 100.0f, "%.0f")) {
			camera.SetMinSpeed(minSpeed);
		}

		float accel = camera.GetAcceleration();
		if (ImGui::SliderFloat("Acceleration##cam", &accel, 1.0f, 100.0f, "%.0f")) {
			camera.SetAcceleration(accel);
		}

		float damping = camera.GetDamping();
		if (ImGui::SliderFloat("Damping##cam", &damping, 1.0f, 100.0f, "%.0f")) {
			camera.SetDamping(damping);
		}
	}

	static void groupAsyncCompute(UIContext& ui)
	{
		Profiler& profiler = *ui.profiler;
		const auto& async = profiler.asyncStats;

		if (!async.bDedicatedQueue)
		{
			ImGui::TextDisabled("Unavailable");
			ImGui::TextWrapped(
				"This device exposes no compute queue family distinct from "
				"graphics. The graph always uses the single-submit path.");
			return;
		}

		ImGui::Checkbox("Enable Async Compute##async", &profiler.enableAsyncCompute);

		//ImGui::Spacing();

		//UI::MetricTable table("AsyncState");
		//if (!table) return;

		//UI::metric("Graphics batches", fmt::format("{}", async.graphicsBatchCount));
		//UI::metric("Async passes", fmt::format("{}", async.asyncPassCount));
		//UI::metric("Overlapped passes", fmt::format("{}", async.overlapPassCount));
		//UI::metric(
		//	"Active this frame",
		//	async.bActiveThisFrame ? "yes" : "no",
		//	async.bActiveThisFrame ? Style::ACCENT : Style::MUTED);
	}

	static void groupAntiAliasing(UIContext& ui)
	{
		RD::RenderToggles& dbg = *ui.dbg;
		Profiler& profiler = *ui.profiler;

		auto& taaSettings = profiler.taaSettings;
		auto& casSettings = profiler.casSettings;

		static constexpr const char* kAAModeLabels[] = { "Off", "TAA", "TAA + CAS" };

		int aaMode = static_cast<int>(dbg.aaMode);
		if (ImGui::Combo("Mode", &aaMode, kAAModeLabels, IM_ARRAYSIZE(kAAModeLabels)))
			dbg.aaMode = static_cast<uint32_t>(aaMode);

		const bool temporalOn = dbg.aaMode != static_cast<uint32_t>(RD::AntiAliasingMethod::AA_OFF);
		const bool sharpenOn = dbg.aaMode == static_cast<uint32_t>(RD::AntiAliasingMethod::AA_TAA_CAS);

		ImGui::BeginDisabled(!temporalOn);
		ImGui::SeparatorText("Temporal");

		ImGui::SliderFloat("Clamp Gamma", &taaSettings.clampGamma, 0.0f, 30.0f);
		ImGui::SliderFloat("Depth Reject Scale", &taaSettings.depthRejectScale, 0.0f, 10.0f);
		ImGui::SliderFloat("Motion Speed Scale", &taaSettings.motionSpeedScale, 0.0001f, 0.02f, "%.4f");
		ImGui::SliderFloat("Sigma Floor", &taaSettings.sigmaFloor, 0.001f, 0.03f, "%.3f");
		ImGui::SliderFloat("Shading Response", &taaSettings.shadingResponse, 1.0f, 10.0f, "%.2f");
		ImGui::SliderFloat("Shading Reject Scale", &taaSettings.shadingRejectScale, 0.0f, 10.0f, "%.2f");
		ImGui::SliderFloat("Motion Clamp Tighten", &taaSettings.motionClampTighten, 0.1f, 1.0f, "%.2f");
		ImGui::SliderFloat("Static Velocity Px", &taaSettings.staticVelocityPx, 0.01f, 0.5f, "%.2f");
		ImGui::SliderFloat("Static Bypass Max", &taaSettings.staticBypassMax, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("Lock Strength", &taaSettings.lockStrength, 0.0f, 1.0f, "%.2f");

		ImGui::EndDisabled();

		ImGui::BeginDisabled(!sharpenOn);
		ImGui::SeparatorText("Sharpening");

		ImGui::SliderFloat("Sharpness", &casSettings.sharpness, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("Denoise", &casSettings.denoise, 0.0f, 1.0f, "%.2f");

		ImGui::EndDisabled();
	}

	static void groupTransparency(UIContext& ui)
	{
		Profiler& profiler = *ui.profiler;
		RD::RenderToggles& dbg = *ui.dbg;

		ImGui::SliderFloat("OIT Z Scale", &profiler.forwardPush.oitDepthScale, 50.0f, 2000.0f, "%.0f");

		UI::separatorText("Glass");

		UIWidgets::toggleU32("Refraction##transp", &dbg.transparentRefraction);
		ImGui::SetItemTooltip("Captures opaque + sky into a blurred mip chain and bends it through glass by IOR and thickness.\n"
			"Off: glass tints the background straight through, no capture pass.");

		UIWidgets::toggleU32("RT Reflections##transp", &dbg.transparentRTReflections);
		ImGui::SetItemTooltip("One traced reflection ray per glass pixel, shaded like opaque RT reflection hits.\n"
			"Off: atmosphere + world probe reflection.");

		UIWidgets::toggleU32("RT Sun Shadow on Glass##transp", &dbg.transparentRTSunShadow);
		ImGui::SetItemTooltip("Glass traces its own sun visibility, skipped wherever the sun adds nothing to the pixel.\n"
			"Only used with the RT sun shadow filter. Off: sun on glass is unshadowed.");

		UIWidgets::toggleU32("Translucent Shadows##transp", &dbg.translucentShadows);
		ImGui::SetItemTooltip("Glass tints RT sun shadows (coloured shadows) and RT reflection rays passing through it.\n"
			"Off: glass casts no shadow and is invisible to reflection rays.");
	}

	static void groupSun(UIContext& ui)
	{
		auto& scene = World::GetScene().GetSceneData();
		auto& sky = ui.profiler->atmosphereSkySettings;

		UI::separatorText("Direction");

		glm::vec3 direction = glm::vec3(scene.sunlightDirection);
		float lengthSq = glm::dot(direction, direction);

		if (!std::isfinite(lengthSq) || lengthSq < 1e-12f)
			direction = glm::vec3(0.0f, 1.0f, 0.0f);
		else
			direction /= std::sqrt(lengthSq);

		// Retain azimuth at the poles, where the direction does not define it.
		static float azimuthDeg = 0.0f;

		float horizontalSq =
			direction.x * direction.x + direction.z * direction.z;

		if (horizontalSq > 1e-10f)
		{
			azimuthDeg = glm::degrees(
				std::atan2(direction.z, direction.x));

			if (azimuthDeg < 0.0f)
				azimuthDeg += 360.0f;
		}

		float elevationDeg = glm::degrees(
			std::asin(glm::clamp(direction.y, -1.0f, 1.0f)));

		bool directionChanged = false;

		directionChanged |= ImGui::SliderFloat(
			"Azimuth##sun",
			&azimuthDeg,
			0.0f, 360.0f,
			"%.2f deg",
			ImGuiSliderFlags_AlwaysClamp);

		ImGui::SetItemTooltip(
			"Full rotation around the world Y axis. "
			"0 = +X, 90 = +Z, 180 = -X, 270 = -Z. "
			"Ctrl-click to enter an exact angle.");

		directionChanged |= ImGui::SliderFloat(
			"Elevation##sun",
			&elevationDeg,
			-90.0f, 90.0f,
			"%.2f deg",
			ImGuiSliderFlags_AlwaysClamp);

		ImGui::SetItemTooltip(
			"0 is the world-horizontal plane. "
			"Positive angles place the sun overhead; negative angles place it below.");

		if (directionChanged)
		{
			float azimuth = glm::radians(azimuthDeg);
			float elevation = glm::radians(elevationDeg);
			float horizontal = std::cos(elevation);

			direction = glm::vec3(
				horizontal * std::cos(azimuth),
				std::sin(elevation),
				horizontal * std::sin(azimuth));

			scene.sunlightDirection = glm::vec4(direction, 0.0f);
		}

		if (ImGui::TreeNode("Direction Vector##sun"))
		{
			glm::vec3 editedDirection = glm::vec3(scene.sunlightDirection);

			if (ImGui::InputFloat3(
				"XYZ##sun",
				glm::value_ptr(editedDirection),
				"%.6f"))
			{
				float editedLengthSq = glm::dot(
					editedDirection, editedDirection);

				if (std::isfinite(editedLengthSq) && editedLengthSq > 1e-12f)
				{
					editedDirection /= std::sqrt(editedLengthSq);
					scene.sunlightDirection = glm::vec4(editedDirection, 0.0f);
				}
			}

			ImGui::SetItemTooltip(
				"World-space direction toward the sun. "
				"Nonzero vectors are normalized when edited.");

			ImGui::TreePop();
		}

		UI::separatorText("Color & Intensity");

		glm::vec3 tint = glm::vec3(scene.sunlightColor);

		const ImGuiColorEditFlags colorFlags =
			ImGuiColorEditFlags_HDR |
			ImGuiColorEditFlags_Float |
			ImGuiColorEditFlags_DisplayRGB |
			ImGuiColorEditFlags_InputRGB;

		bool tintChanged = ImGui::ColorEdit3(
			"Tint##sun",
			glm::value_ptr(tint),
			colorFlags);

		ImGui::SetItemTooltip(
			"Linear RGB tint. Values above 1 are supported. "
			"Tint is normalized to unit luminance; intensity is controlled separately.");

		if (ImGui::Button("Neutral White##sun"))
		{
			tint = glm::vec3(1.0f);
			tintChanged = true;
		}

		if (tintChanged)
		{
			if (std::isfinite(tint.x) &&
				std::isfinite(tint.y) &&
				std::isfinite(tint.z))
			{
				tint = glm::max(tint, glm::vec3(0.0f));

				float luminance =
					0.2126f * tint.r +
					0.7152f * tint.g +
					0.0722f * tint.b;

				// A black tint cannot be normalized.
				// Use zero illuminance to turn sunlight off.
				if (luminance > 1e-6f)
				{
					tint /= luminance;

					scene.sunlightColor = glm::vec4(
						tint, scene.sunlightColor.w);
				}
			}
		}

		float illuminance = scene.sunlightColor.w;

		if (ImGui::DragFloat(
			"Illuminance##sun",
			&illuminance,
			100.0f,
			0.0f, 1.0e9f,
			"%.1f lux",
			ImGuiSliderFlags_AlwaysClamp))
		{
			if (std::isfinite(illuminance))
				scene.sunlightColor.w = std::max(illuminance, 0.0f);
		}

		ImGui::SetItemTooltip(
			"Solar illuminance before atmospheric attenuation. "
			"Ctrl-click for exact input. Zero disables the solar source.");

		UI::separatorText("Sun Disc");

		ImGui::SliderFloat(
			"Angular Radius##sun",
			&sky.sunAngularRadiusDeg,
			0.05f, 4.0f,
			"%.4f deg",
			ImGuiSliderFlags_AlwaysClamp);

		ImGui::SetItemTooltip(
			"Disc radiance adjusts with area to preserve illuminance.");

		if (ImGui::TreeNode("Solar Scale##sun"))
		{
			ImGui::DragFloat(
				"Multiplier##sun",
				&sky.solarIntensityScale,
				0.01f,
				0.0f, 100.0f,
				"%.3f",
				ImGuiSliderFlags_AlwaysClamp);

			ImGui::SetItemTooltip(
				"Additional multiplier applied by the atmosphere lighting. "
				"Keep at 1 for direct control through Illuminance.");

			ImGui::TreePop();
		}
	}

	static void groupLocalLights(UIContext& ui)
	{
		(void)ui;

		bool dynamicLights = LightingSystem::_dynamicLightsEnabled;
		if (ImGui::Checkbox("Dynamic Lights##light", &dynamicLights)) {
			LightingSystem::_dynamicLightsEnabled = dynamicLights ? 1u : 0u;
		}

		static uint32_t targetLightCount = 0u;
		if (UIWidgets::sliderU32("Light Count##light", &targetLightCount, 0u, static_cast<uint32_t>(RD::MAX_VISIBLE_LIGHTS))) {
			LightingSystem::SetTargetActiveLightCount(targetLightCount);
		}

		const uint32_t activeCount = LightingSystem::GetActiveLightCount();

		UI::MetricTable table("LightCounts");
		if (table) {
			UI::metric("Active", fmt::format("{} / {}", activeCount, static_cast<uint32_t>(RD::MAX_VISIBLE_LIGHTS)));
		}
	}

	static void groupFlashlight(UIContext& ui)
	{
		(void)ui;

		auto& settings = LightingSystem::_flashlightSettings;
		auto& flashlight = LightingSystem::_mainFlashLight;

		ImGui::SliderFloat(
			"Lag Strength", &flashlight.m_lagStrength,
			10.0f, 100.0f
		);

		ImGui::SliderFloat(
			"Sway Strength", &flashlight.m_swayStrength,
			0.001f, 0.1f, "%.3f"
		);

		ImGui::SliderFloat(
			"Source Radius##light", &settings.sourceRadius,
			0.0f, 0.2f, "%.3f"
		);

		ImGui::SliderFloat(
			"Lumens##light", &settings.lumens,
			50.0f, 5000.0f, "%.0f lm"
		);

		ImGui::SliderFloat(
			"Light Range##light", &settings.radius,
			5.0f, 100.0f, "%.1f"
		);

		ImGui::SliderFloat(
			"Outer Half Angle##light", &settings.outerDeg,
			1.0f, 85.0f, "%.1f deg"
		);

		settings.innerDeg = glm::clamp(
			settings.innerDeg, 0.0f, settings.outerDeg - 0.1f
		);

		ImGui::SliderFloat(
			"Inner Half Angle##light", &settings.innerDeg,
			0.0f, settings.outerDeg - 0.1f, "%.1f deg"
		);

		ImGui::SliderFloat(
			"Offset Right##light", &settings.offsetRight,
			-0.2f, 0.2f, "%.3f"
		);

		ImGui::SliderFloat(
			"Offset Up/Down##light", &settings.offsetDown,
			-0.2f, 0.2f, "%.3f"
		);

		ImGui::SliderFloat(
			"Offset Forward##light", &settings.offsetFwd,
			-0.2f, 0.2f, "%.3f"
		);

		const float maxNear = glm::min(3.0f, settings.radius * 0.5f);

		settings.nearProj = glm::clamp(
			settings.nearProj, 0.001f, maxNear
		);

		ImGui::SliderFloat(
			"Shadow Near Plane##light", &settings.nearProj,
			0.001f, maxNear, "%.3f"
		);

		ImGui::SliderFloat(
			"Shadow Far Scale##light", &settings.farProjScale,
			1.0f, 3.0f, "%.2f"
		);

		ImGui::Text(
			"Shadow FOV: %.1f deg", settings.outerDeg * 2.0f
		);
	}


	static void rtShadowParamsUI(RTShadowParams& p, const char* id, float tMaxMax)
	{
		auto label = [id](const char* name) {
			static char buf[96];
			snprintf(buf, sizeof(buf), "%s##%s", name, id);
			return buf;
			};

		ImGui::SliderFloat(label("Ray TMin"), &p.rayTMin, 0.0001f, 0.1f, "%.4f",
			ImGuiSliderFlags_Logarithmic);
		ImGui::SliderFloat(label("Ray TMax"), &p.rayTMax, 5.0f, tMaxMax);

		ImGui::SliderFloat(label("Normal Bias"), &p.normalBias, 0.0f, 0.25f, "%.3f");
		ImGui::SetItemTooltip("Flat world-space offset along the surface normal.");

		ImGui::SliderFloat(label("Slope Bias"), &p.rayBias, 0.0f, 1e-3f, "%.5f",
			ImGuiSliderFlags_Logarithmic);
		ImGui::SetItemTooltip("Scaled by distance from camera. Total = normal + slope * dist.");
	}

	// Opacity micromaps live on the BLAS, so they apply to every RT pass: shadows, reflections, GI and probes.
	static void groupOpacityMicromaps(UIContext& ui)
	{
		Profiler& profiler = *ui.profiler;
		const OpacityMicromapStatus& status = profiler.opacityMicromapStatus;
		auto& settings = profiler.opacityMicromapSettings;

		if (!status.supported)
		{
			// Access stops here: no toggle on hardware without VK_EXT_opacity_micromap.
			{
				UI::DisabledScope disabled(true);
				bool unsupported = false;
				ImGui::Checkbox("Opacity Micromaps##omm", &unsupported);
			}
			ImGui::SetItemTooltip("VK_EXT_opacity_micromap is not supported on this GPU.");
			return;
		}

		{
			UI::DisabledScope disabled(!status.built);
			ImGui::Checkbox("Opacity Micromaps##omm", &settings.enabled);
		}
		ImGui::SetItemTooltip(
			"Alpha-tested BLASes resolve known opaque/transparent micro-triangles in hardware.\n"
			"Off swaps the TLAS back to the plain BLASes for comparison (no rebuild).");

		if (status.built)
		{
			const double mib = 1.0 / (1024.0 * 1024.0);

			UI::MetricTable table("OMMState");
			if (table)
			{
				UI::metric("State", status.active ? "active" : "inactive",
					status.active ? Style::GOOD : Style::MUTED);
				UI::metric("Source", status.loadedFromCache ? "cache" : "baked");
				UI::metric("Meshes", UI::formatCount(status.meshCount));
				UI::metric("Triangles", UI::formatCount(status.triangleCount));
				UI::metric("Unique micromaps", UI::formatCount(status.uniqueMicromapCount));
				UI::metric("Special-index tris", UI::formatCount(status.specialIndexTriangleCount));
				UI::metric("Level", fmt::format("{}", status.subdivisionLevel));
				UI::metric("Memory", fmt::format("{:.1f} MiB micromaps + {:.1f} MiB BLAS",
					static_cast<double>(status.micromapBytes) * mib,
					static_cast<double>(status.blasBytes) * mib));
			}
		}
		else
		{
			ImGui::TextDisabled("No alpha-tested RT meshes built yet.");
		}

		UI::separatorText("Bake");

		int level = static_cast<int>(settings.subdivisionLevel);
		if (ImGui::SliderInt("Subdivision Level##omm", &level, 2, static_cast<int>(std::min(status.maxSubdivisionLevel, 7u))))
			settings.subdivisionLevel = static_cast<uint32_t>(level);
		ImGui::SetItemTooltip("4^level micro-triangles per triangle. Applies on rebuild.");

		int maxTexels = static_cast<int>(settings.maxTexelsPerAxis);
		if (ImGui::SliderInt("Max Texels Per Axis##omm", &maxTexels, 4, 128))
			settings.maxTexelsPerAxis = static_cast<uint32_t>(maxTexels);
		ImGui::SetItemTooltip("Micro-triangles covering more mip 0 texels than this stay unknown (shader alpha test). Applies on rebuild.");

		{
			// A rebuild destroys the OMM BLASes the address table still points at while active.
			UI::DisabledScope disabled(status.active);
			if (ImGui::Button("Rebuild Micromaps##omm"))
				profiler.opacityMicromapRebuildRequested = true;
		}
		ImGui::SetItemTooltip(status.active
			? "Turn Opacity Micromaps off before rebuilding."
			: "Re-bakes on the GPU and overwrites the cache file.");
	}

	static void groupShadows(UIContext& ui)
	{
		RD::RenderToggles& dbg = *ui.dbg;
		Profiler& profiler = *ui.profiler;

		bool shadows = dbg.enableShadows != 0u;
		bool contact = dbg.enableSSS != 0u;

		if (ImGui::Checkbox("Enable Shadows##rt", &shadows)) {
			dbg.enableShadows = shadows ? 1u : 0u;
		}

		if (!dbg.enableShadows) return;

		auto& shadowControl = World::GetScene().GetShadowControls();

		ImGui::Spacing();
		UI::separatorText("Sun Shadow Mode");

		const char* sunFilterModes[] = { "PCF", "PCSS", "Ray-Traced" };
		int sunFilter = static_cast<int>(dbg.sunShadowFilter);

		if (ImGui::Combo("Filter Mode##rt", &sunFilter, sunFilterModes, IM_ARRAYSIZE(sunFilterModes)))
		{
			dbg.sunShadowFilter = static_cast<uint32_t>(sunFilter);
		}
		ImGui::SetItemTooltip(
			"Ray-Traced: base ray per pixel, extra rays in penumbra tiles, alpha transmission,\n"
			"SIGMA translucency. Optional raster far field past the RT range.");

		const bool bRTShadows = RD::IsRTSunShadowFilter(dbg.sunShadowFilter);
		const bool bRasterFarField = bRTShadows && profiler.rtSunShadows.rasterFarField;

		if (bRTShadows)
		{
			UI::separatorText("Ray-Traced Sun Shadows");

			auto& rtSunShadows = profiler.rtSunShadows;

			int penumbraRays = static_cast<int>(rtSunShadows.penumbraRays);
			if (ImGui::SliderInt("Penumbra Rays##rt", &penumbraRays, 1, static_cast<int>(RD::RT_SHADOW_MAX_PENUMBRA_RAYS)))
				rtSunShadows.penumbraRays = static_cast<uint32_t>(penumbraRays);
			ImGui::SetItemTooltip(
				"Rays per pixel in 8x8 tiles where the base rays disagree (and their neighbours).\n"
				"1 = base ray only.");

			ImGui::SliderFloat("Refine Max Penumbra##rt", &rtSunShadows.refineMaxRadiusPx, 0.0f, 16.0f, "%.1f px");
			ImGui::SetItemTooltip(
				"Tiles whose narrowest base penumbra is at least this wide skip the extra rays;\n"
				"SIGMA filters wide penumbras well from one ray. 0 = refine every mixed tile.");

			ImGui::DragFloatRange2("Refine Variation##rt",
				&rtSunShadows.refineVariationLow, &rtSunShadows.refineVariationHigh,
				0.005f, 0.0f, 1.0f, "%.3f", "%.3f");
			ImGui::SetItemTooltip(
				"Mean visibility difference between neighbouring base rays in a tile.\n"
				"Below the low end a tile keeps 1 ray; at the high end it gets Penumbra Rays.\n"
				"A clean shadow edge sits near 0.07; overlapping occluders push towards 0.5.");

			ImGui::Checkbox("Raster Far Field##rt", &rtSunShadows.rasterFarField);
			ImGui::SetItemTooltip(
				"Rays stop at the RT range; PCSS cascades shade past it (cascades drop to Medium when enabled).\n"
				"Off: everything is ray traced and the cascade atlas is released.");

			if (rtSunShadows.rasterFarField)
			{
				ImGui::SliderFloat("RT Range##rt", &rtSunShadows.rtRange, 5.0f, 300.0f, "%.0f m");
				ImGui::SetItemTooltip("View depth where rays stop. Cascades fully inside it are skipped.");

				ImGui::SliderFloat("Blend Band##rt", &rtSunShadows.blendBand, 0.5f, std::max(rtSunShadows.rtRange, 0.5f), "%.1f m");
				ImGui::SetItemTooltip("Cascades fade in over this distance before the RT range ends.");

				ImGui::TextDisabled("Screen-space shadows cover past Shadow Far when Contact Shadows are on.");
			}
		}

		if (!bRTShadows || bRasterFarField)
		{
			if (bRasterFarField)
				UI::separatorText("Far Field Cascades");

			const char* qualityModes[] = { "Low", "Medium", "High" };
			int currentQuality = static_cast<int>(profiler.shadowQuality);

			if (ImGui::Combo(
				"Shadow Quality",
				&currentQuality,
				qualityModes,
				IM_ARRAYSIZE(qualityModes)))
			{
				profiler.shadowQuality =
					static_cast<RD::ShadowQuality>(currentQuality);
			}

			int shadowFar = static_cast<int>(shadowControl.shadowFar);

			ImGui::SliderInt(
				"Shadow Far##rt",
				&shadowFar,
				150,
				1500);

			if (shadowFar != static_cast<int>(shadowControl.shadowFar))
			{
				shadowControl.shadowFar = static_cast<float>(shadowFar);
				World::GetScene().ShouldUpdateCascadeSplits();
			}

			float splitLambda = shadowControl.splitLambda;
			ImGui::SliderFloat("Split Lambda##rt", &splitLambda, 0.94, 0.97, "%.2f");
			if (splitLambda != shadowControl.splitLambda)
			{
				shadowControl.splitLambda = splitLambda;
				World::GetScene().ShouldUpdateCascadeSplits();
			}

			int cascadeLod[RD::MAX_SHADOW_CASCADES];
			for (uint32_t cascade = 0u; cascade < RD::MAX_SHADOW_CASCADES; ++cascade)
				cascadeLod[cascade] = static_cast<int>(shadowControl.cascadeShadowLod[cascade]);

			if (ImGui::SliderInt4("Cascade Shadow LODs##rt", cascadeLod, 0, 2))
			{
				for (uint32_t cascade = 0u; cascade < RD::MAX_SHADOW_CASCADES; ++cascade)
					shadowControl.cascadeShadowLod[cascade] = static_cast<uint32_t>(cascadeLod[cascade]);
			}
			ImGui::SetItemTooltip("Shadow LOD drawn into each cascade (0 = shadowLod0 ... 2 = shadowLod2).");

			if (dbg.sunShadowFilter == static_cast<uint32_t>(RD::SunShadowFilter::PCSS) || bRasterFarField)
			{
				ImGui::SliderFloat(
					"Sun Angular Radius##rt",
					&shadowControl.sunAngularRadiusDeg,
					0.0f,
					6.0f,
					"%.2f deg");

				ImGui::SliderFloat(
					"Min Radius (texels)##rt",
					&shadowControl.minFilterRadiusTexels,
					0.25f,
					4.0f,
					"%.2f");

				ImGui::SliderFloat(
					"Search Scale##rt",
					&shadowControl.searchRadiusScale,
					0.5f,
					2.0f,
					"%.2f");

				ImGui::SliderFloat(
					"Max Normal Offset##rt",
					&shadowControl.maxNormalOffsetTexels,
					1.0f,
					12.0f,
					"%.1f");

				ImGui::DragFloat4(
					"Max Radius (texels)##rt",
					&shadowControl.pcssMaxRadiusTexels.x,
					0.1f,
					1.0f,
					48.0f,
					"%.1f");
			}
		}

		if (bRTShadows)
		{
			UI::separatorText("Shadow Rays");

			rtShadowParamsUI(
				profiler.rtShadowPush.shadow,
				"rtsh",
				1500.0f);
		}


		ImGui::Spacing();
		UI::separatorText("Contact Shadows");

		if (ImGui::Checkbox("Enable Screen Space Contact Shadows##rt", &contact)) {
			dbg.enableSSS = contact ? 1u : 0u;
		}

		if (dbg.enableSSS)
		{
			auto& contactShadowSettings = profiler.contactShadowsSettings;

			ImGui::SliderFloat(
				"Surface Thickness##rt",
				&contactShadowSettings.surfaceThickness,
				0.0001f,
				0.02f,
				"%.4f");

			ImGui::SliderFloat(
				"Bilinear Threshold##rt",
				&contactShadowSettings.bilinearThreshold,
				0.001f,
				0.2f,
				"%.3f");

			int shadowContrastInt =
				static_cast<int>(contactShadowSettings.shadowContrast);

			ImGui::SliderInt(
				"Shadow Contrast##rt",
				&shadowContrastInt,
				1,
				8);

			contactShadowSettings.shadowContrast =
				static_cast<float>(shadowContrastInt);

			ImGui::Spacing();
			UI::separatorText("Contact Band");

			bool gateDistance = (contactShadowSettings.contactGateFlags & SSS_CONTACT_GATE_DISTANCE) != 0u;
			bool gateCrease = (contactShadowSettings.contactGateFlags & SSS_CONTACT_GATE_CREASE) != 0u;

			ImGui::Checkbox("Gate By Distance##sss", &gateDistance);
			ImGui::SetItemTooltip("Near field keeps only occluders within the contact band of the receiver.");

			ImGui::Checkbox("Gate By Crease##sss", &gateCrease);
			ImGui::SetItemTooltip("Near field keeps only hits where receiver and occluder meet at <= ~90 degrees.");

			contactShadowSettings.contactGateFlags =
				(gateDistance ? SSS_CONTACT_GATE_DISTANCE : 0u) |
				(gateCrease ? SSS_CONTACT_GATE_CREASE : 0u);

			if (contactShadowSettings.contactGateFlags != 0u)
			{
				ImGui::SliderFloat(
					"Gap Base (m)##sss",
					&contactShadowSettings.contactGapBase,
					0.005f,
					0.5f,
					"%.3f",
					ImGuiSliderFlags_Logarithmic);

				ImGui::SliderFloat(
					"Gap Slope (m/m)##sss",
					&contactShadowSettings.contactGapSlope,
					0.0f,
					0.01f,
					"%.4f");

				ImGui::SliderFloat(
					"Min NdotL##sss",
					&contactShadowSettings.contactMinNdotL,
					0.02f,
					1.0f,
					"%.2f");

				ImGui::SliderFloat(
					"Crease Cos Full##sss",
					&contactShadowSettings.creaseCosFull,
					-0.5f,
					0.5f,
					"%.2f");

				ImGui::SliderFloat(
					"Crease Cos Zero##sss",
					&contactShadowSettings.creaseCosZero,
					contactShadowSettings.creaseCosFull,
					0.9f,
					"%.2f");

				ImGui::DragFloatRange2(
					"Full Detail Range##sss",
					&contactShadowSettings.fullDetailStart,
					&contactShadowSettings.fullDetailEnd,
					0.5f,
					0.0f,
					500.0f,
					"%.1f m");
			}
		}
	}

	static constexpr uint32_t kRTGIFlagRadianceCache = 1u;
	static constexpr uint32_t kRTGIFlagTemporal = 2u;
	static constexpr uint32_t kRTGIFlagSpatial = 4u;
	static constexpr uint32_t kRTGIFlagTemporalValidation = 8u;
	static constexpr uint32_t kRTGIFlagScreenTrace = 16u;
	static constexpr uint32_t kRTGIFlagRadianceHash = RTGI_FLAG_RADIANCE_HASH;

	static constexpr uint32_t kRadianceHashJitterPosition = 1u;
	static constexpr uint32_t kRadianceHashJitterDirection = 2u;
	static constexpr uint32_t kRadianceHashNormalBucket = 4u;

	static bool s_rtgiDisabled = false;

	static bool isRTGIOn(const RD::RenderToggles& dbg)
	{
		return dbg.giMode == static_cast<uint32_t>(RD::GIMethod::RTGI);
	}

	static void enforceGIMode(RD::RenderToggles& dbg)
	{
		dbg.giMode = static_cast<uint32_t>(s_rtgiDisabled ? RD::GIMethod::OFF : RD::GIMethod::RTGI);
	}

	// Deferred hit binning per RT pass. Off = the single-pass inline-shading trace, for A/B timing.
	static void rtHitBinningToggleReflections(UIContext& ui)
	{
		ImGui::Checkbox("Deferred Hit Binning##rtr", &ui.profiler->enableRTHitBinningReflections);
		ImGui::SetItemTooltip(
			"Per bounce: trace -> material bin -> sorted shade.\n"
			"Off runs the single-pass bounce loop with inline hit shading.\n"
			"Wins depend on hardware, material count and roughness cutoff;");
	}

	static void rtHitBinningToggleGI(UIContext& ui)
	{
		ImGui::Checkbox("Deferred Hit Binning##rtgi", &ui.profiler->enableRTHitBinningGI);
		ImGui::SetItemTooltip(
			"Trace -> material bin -> sorted shade for the RTGI candidate rays.\n"
			"Off runs the single-pass trace with inline hit shading.\n");
	}

	static void groupRTGI(UIContext& ui)
	{
		RD::RenderToggles& dbg = *ui.dbg;
		Profiler& profiler = *ui.profiler;

		if (!isRTGIOn(dbg))
		{
			ImGui::TextColored(Style::WARN, "RTGI disabled (Debug > Global Illumination).");
			return;
		}

		auto& t = profiler.forwardPush;
		auto& trace = profiler.rtgiPush;
		auto& spatial = profiler.rtgiSpatialPush;
		auto& probeTrace = profiler.wpTracePush;

		rtHitBinningToggleGI(ui);

		ImGui::Checkbox("Ray Sort##rtgi", &profiler.enableRTGIRaySort);
		ImGui::SetItemTooltip(
			"Sorts RT rays by screen tile + direction before the BVH trace.\n"
			"Improves traversal coherence, including the shadow rays fired by hit shading,\n"
			"so the gain grows with light count. No cost in light scenes.");

		ImGui::SliderFloat("GI Intensity##gi", &t.giIntensity, 0.0f, 25.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("RTGI is in physical units. Anything other than 1.0 is a global scale on indirect light.");

		if (t.giIntensity != 1.0f)
		{
			ImGui::SameLine();
			if (ImGui::SmallButton("Physical##gi")) t.giIntensity = 1.0f;
			ImGui::TextColored(Style::WARN, "Non-physical GI scale: dark areas are lifted %.2fx", t.giIntensity);
		}

		UI::separatorText("Presets (A/B)");

		if (ImGui::Button("Reference##rtgi")) trace.flags = 0u;
		ImGui::SetItemTooltip("Full-length rays, no radiance cache, no reuse. Ground truth for the probe path.");
		ImGui::SameLine();
		if (ImGui::Button("Cache Only##rtgi")) trace.flags = kRTGIFlagRadianceCache;
		ImGui::SetItemTooltip("Near-field ray + radiance cache, 1 spp, no ReSTIR.");
		ImGui::SameLine();
		if (ImGui::Button("Full ReSTIR##rtgi"))
			trace.flags = kRTGIFlagRadianceCache | kRTGIFlagTemporal | kRTGIFlagSpatial |
			kRTGIFlagScreenTrace | kRTGIFlagRadianceHash;

		if (ImGui::Button("Single Bounce##rtgi"))
		{
			trace.probeFeedback = 0.0f;
			probeTrace.probeFeedback = 0.0f;
		}
		ImGui::SetItemTooltip("Zero probe irradiance at every hit: sky + one bounce of direct light only.");
		ImGui::SameLine();
		if (ImGui::Button("Infinite Bounce##rtgi"))
		{
			trace.probeFeedback = 1.0f;
			probeTrace.probeFeedback = 1.0f;
		}

		UI::separatorText("Pipeline");

		ImGui::CheckboxFlags("Radiance Cache##rtgi", &trace.flags, kRTGIFlagRadianceCache);
		ImGui::SetItemTooltip("Terminate near-field misses in the probe radiance atlas. Off traces every ray to Max Ray T.");
		ImGui::CheckboxFlags("Temporal Reuse##rtgi", &trace.flags, kRTGIFlagTemporal);
		ImGui::CheckboxFlags("Spatial Reuse##rtgi", &trace.flags, kRTGIFlagSpatial);
		ImGui::CheckboxFlags("Temporal Validation##rtgi", &trace.flags, kRTGIFlagTemporalValidation);
		ImGui::CheckboxFlags("Screen Trace##rtgi", &trace.flags, kRTGIFlagScreenTrace);
		ImGui::SetItemTooltip("Short screen-space march before the near-field ray. Confident hits reuse last frame's diffuse radiance; misses fall back to RT from the original origin.");

		UI::separatorText("Trace");

		ImGui::DragFloat("Max Ray T##rtgi", &trace.maxRayT, 0.5f, 1.0f, 1000.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);

		{
			UI::DisabledScope disabled((trace.flags & kRTGIFlagRadianceCache) == 0u);
			ImGui::SliderFloat("Near Field Scale##rtgi", &trace.nearFieldScale, 0.5f, 8.0f, "%.2f x spacing", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SetItemTooltip("Explicit ray length before the radiance cache takes over.");
		}

		ImGui::SliderFloat("Hit Mip Bias##rtgi", &trace.hitMipBias, 0.0f, 6.0f, "%.2f");

		if (ImGui::TreeNode("Ray Offsets##rtgi"))
		{
			rtShadowParamsUI(trace.shadow, "rtgi", 1500.0f);
			ImGui::TreePop();
		}

		if ((trace.flags & kRTGIFlagScreenTrace) != 0u)
		{
			UI::separatorText("Screen Trace");

			UIWidgets::sliderU32("Steps##rtgis", &trace.screenSteps, 4u, 32u);
			ImGui::SliderFloat("Max Distance##rtgis", &trace.screenMaxDistance, 0.25f, 8.0f, "%.2f m");
			ImGui::SetItemTooltip("Also capped by the near-field distance.");
			ImGui::SliderFloat("Min Distance##rtgis", &trace.screenMinDistance, 0.0f, 0.5f, "%.3f m");
			ImGui::SliderFloat("Edge Fade Pixels##rtgis", &trace.screenEdgeFadePixels, 0.0f, 256.0f, "%.0f");
			ImGui::SetItemTooltip("Screen-border band where hits dither over to RT. Match the reflection band (96).");

			ImGui::SliderFloat("Thickness##rtgis", &trace.screenThickness, 0.01f, 1.0f, "%.3f");
			ImGui::SliderFloat("Thickness Per Meter##rtgis", &trace.screenThicknessPerMeter, 0.0f, 0.1f, "%.4f");
			ImGui::SliderFloat("Reproj Tolerance##rtgis", &trace.screenReprojTolerance, 0.005f, 0.2f, "%.3f");
			ImGui::SliderFloat("Min Facing##rtgis", &trace.screenMinFacing, 0.0f, 0.5f, "%.2f");

			trace.screenMinDistance = std::min(trace.screenMinDistance, trace.screenMaxDistance);
		}

		UI::separatorText("Hit Shading");

		ImGui::SliderFloat("Probe Feedback##rtgi", &trace.probeFeedback, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("Probe irradiance added at per-pixel hits (second bounce onward).");
		UIWidgets::sliderU32("Light Candidates##rtgi", &trace.maxLights, 0u, 16u);
		ImGui::SetItemTooltip("RIS candidates per hit for local lights. 0 disables local lights in GI.");

		UI::separatorText("Probe Hit Shading");

		ImGui::SliderFloat("Probe Feedback##wpt", &probeTrace.probeFeedback, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("Recursive bounce inside the probe cache. Values below 1 shorten the bounce chain.");
		UIWidgets::sliderU32("Light Candidates##wpt", &probeTrace.maxLights, 0u, 8u);
		ImGui::SliderFloat("Hit Mip Bias##wpt", &probeTrace.hitMipBias, 0.0f, 6.0f, "%.2f");

		UI::separatorText("RT Lights");

		{
			auto& lights = profiler.rtLightSettings;

			ImGui::Checkbox("ReGIR##rtlights", &lights.regir);
			ImGui::SetItemTooltip("Light candidates come from a reservoir grid on the world probe clipmap. Off samples the whole list by power.");

			{
				UI::DisabledScope disabled(!lights.regir);
				UIWidgets::sliderU32("Cell Slots##rtlights", &lights.gridSlots, 1u, RD::REGIR_MAX_SLOTS);
				UIWidgets::sliderU32("Build Candidates##rtlights", &lights.gridBuildCandidates, 1u, 32u);
				ImGui::SetItemTooltip("Power-sampled lights resampled into each cell slot per frame.");
				UIWidgets::sliderU32("History##rtlights", &lights.gridHistory, 0u, 32u);
				ImGui::SetItemTooltip("Reuse each slot's previous-frame light, worth up to this many frames of candidates. 0 rebuilds every slot from scratch.");
			}

			ImGui::Checkbox("Emissive Triangles##rtlights", &lights.emissiveTriangles);
			ImGui::SetItemTooltip("Gather emissive triangles from RT instances into the light list every frame.");

			{
				UI::DisabledScope disabled(!lights.emissiveTriangles);
				UIWidgets::sliderU32("Triangle Budget##rtlights", &lights.triangleBudget, 256u, RD::MAX_RT_TRIANGLE_LIGHTS);
				ImGui::SliderFloat("Gather Distance##rtlights", &lights.gatherDistance, 8.0f, 512.0f, "%.0f m", ImGuiSliderFlags_AlwaysClamp);
				ImGui::SliderFloat("Triangle Max Range##rtlights", &lights.triangleMaxRange, 1.0f, 64.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
				ImGui::SliderFloat("Min Triangle Nits##rtlights", &lights.minTriangleLuminance, 0.0f, 10.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
			}
		}

		UI::separatorText("Spatial Reuse");

		{
			UI::DisabledScope disabled((trace.flags & kRTGIFlagSpatial) == 0u);
			UIWidgets::sliderU32("Neighbors##rtgi", &spatial.neighborCount, 0u, 8u);
			ImGui::SliderFloat("Radius##rtgi", &spatial.spatialRadius, 2.0f, 32.0f, "%.1f px", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SetItemTooltip("Half-resolution pixels. At most one visibility ray per pixel regardless of count.");
		}

		UI::separatorText("Radiance Hash");

		ImGui::CheckboxFlags("Radiance Binning##rtgi", &trace.flags, kRTGIFlagRadianceHash);
		ImGui::SetItemTooltip("Bins the spatial output into world-space cells sized by hit distance, then resolves each pixel to its bin mean before NRD.");

		{
			auto& gather = profiler.rtgiHashGatherPush;

			UI::DisabledScope disabled((trace.flags & kRTGIFlagRadianceHash) == 0u);
			ImGui::SliderFloat("Voxel Size##rtgihash", &spatial.hashVoxelSize, 0.05f, 1.0f, "%.3f m", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SetItemTooltip("Cascade 0 cell side. Hits closer than 4 * sqrt(3) * this keep their per-pixel signal.");
			UIWidgets::sliderU32("Cascades##rtgihash", &spatial.hashCascadeCount, 1u, 12u);
			ImGui::SliderFloat("Blend##rtgihash", &gather.blend, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			UIWidgets::sliderU32("Min Samples##rtgihash", &gather.minSamples, 2u, 64u);
			ImGui::CheckboxFlags("Jitter Position##rtgihash", &spatial.hashFlags, kRadianceHashJitterPosition);
			ImGui::CheckboxFlags("Jitter Direction##rtgihash", &spatial.hashFlags, kRadianceHashJitterDirection);
			ImGui::SetItemTooltip("Per-frame random rotation of the direction octants. Helps on blocky, axis-aligned geometry.");
			ImGui::CheckboxFlags("Normal Bucket##rtgihash", &spatial.hashFlags, kRadianceHashNormalBucket);
			ImGui::SetItemTooltip("Adds the dominant normal axis to the key so the faces of a corner never share a bin.");
		}

		const ImVec2 extent = ImVec2(trace.halfResSize.x, trace.halfResSize.y);
		const double reservoirMiB = double(extent.x) * double(extent.y) * 64.0 / (1024.0 * 1024.0);

		UI::MetricTable table("RTGIState");
		if (table)
		{
			UI::metric("Trace extent", fmt::format("{:.0f} x {:.0f}", extent.x, extent.y));
			UI::metric("Reservoirs", fmt::format("{:.1f} MiB", reservoirMiB));
			UI::metric("Mode", trace.flags == 0u ? "Reference" :
				trace.flags == kRTGIFlagRadianceCache ? "Cache only" : "ReSTIR",
				trace.flags == 0u ? Style::WARN : Style::MUTED);
		}
	}

	static void groupWorldProbes(UIContext& ui)
	{
		auto& s = ui.profiler->worldProbeSettings;
		const WorldProbeHeader& h = ui.renderer->GetWorldProbeHeader();
		const bool rtgiOn = isRTGIOn(*ui.dbg);

		ImGui::SeparatorText("System");
		ImGui::Checkbox("Enable World Probes##wp", &s.enabled);
		if (rtgiOn && !s.enabled) ImGui::TextColored(Style::WARN, "RTGI loses its radiance cache and hit irradiance.");
		ImGui::Checkbox("Pause Regular Updates##wp", &s.pauseUpdates);
		ImGui::SetItemTooltip("Pauses the regular full and relight round robins. Newly scrolled-in and reset probes still initialize.");
		ImGui::Checkbox("Freeze Clipmaps##wp", &s.freezeClipmaps);
		ImGui::SetItemTooltip("Holds the resident windows in place. Regular lighting and geometry updates continue.");
		ImGui::Checkbox("Fog Probe Cache##wp", &s.cacheFog);
		ImGui::Checkbox("Transparent Probe Cache##wp", &s.cacheTransparency);
		ImGui::SetItemTooltip("Off means zero cached probe lighting for transparents, not automatic direct sampling.");

		ImGui::Text("Sky revision %u | Geometry revision %u", h.revisions.z, h.revisions.w);
		ImGui::SetItemTooltip("Sky revision advances on atmosphere edits and when the sun moves past ~1 degree or its color changes past 5%%. "
			"Each advance drops sky and bounce history and starts a full-trace sweep. It should not move while only the camera moves.");

		ImGui::SeparatorText("Clipmap");
		ImGui::Checkbox("Follow Camera##wp", &s.followCamera);
		if (!s.followCamera) ImGui::DragFloat3("Anchor##wp", &s.anchor.x, 0.5f);
		ImGui::DragFloat3("Center Bias##wp", &s.centerBias.x, 0.1f);
		ImGui::DragFloat("Base Spacing##wp", &s.baseSpacing, 0.1f, 0.1f, 100.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("Changing base spacing resets all five cascades. Also scales the RTGI near-field length.");
		ImGui::SliderFloat("View Forward Bias##wp", &s.viewForwardBias, 0.0f, 1.0f, "%.2f");
		ImGui::SliderFloat("Scroll Hysteresis##wp", &s.scrollHysteresis, 0.0f, 4.0f, "%.2f cells");
		ImGui::SliderFloat("Cascade Edge Fade##wp", &s.cascadeEdgeFade, 0.01f, 3.0f, "%.2f cells");

		if (ImGui::TreeNode("Cascades##wp"))
		{
			for (uint32_t c = 0u; c < 5u; ++c)
			{
				const auto& d = h.cascades[c];
				const float spacing = d.originSpacing.w;
				ImGui::Text("C%u: %.2f m | 16 x 8 x 16 | 2048 probes", c, spacing);
				ImGui::Text("  Base %d, %d, %d | Footprint %.1f x %.1f x %.1f m",
					d.baseCell.x, d.baseCell.y, d.baseCell.z, spacing * 16.0f, spacing * 8.0f, spacing * 16.0f);
				ImGui::Text("  Full %u + %u | Relight %u + %u", d.schedule.x, d.schedule.y, d.schedule.z, d.schedule.w);
				ImGui::Text("  RTGI near field %.1f m", spacing * ui.profiler->rtgiPush.nearFieldScale);
			}
			ImGui::TreePop();
		}

		const double mib = 1.0 / (1024.0 * 1024.0);
		constexpr size_t probes = GetWorldProbeBufferBytes(RD::WORLD_PROBE_COUNT);
		constexpr size_t visibility = GetWorldProbeVisibilityBytes();
		constexpr size_t radiance = GetWorldProbeRadianceBytes();
		constexpr size_t schedule = GetWorldProbeScheduleBytes();
		constexpr size_t summary = GetWorldProbeSummaryBytes();
		{
			UI::MetricTable table("WorldProbeMemory");
			if (table)
			{
				UI::metric("Probes", fmt::format("{:.3f} MiB", probes * mib));
				UI::metric("Visibility atlas (RG8)", fmt::format("{:.3f} MiB", visibility * mib));
				UI::metric("Radiance atlas (RGBA16F)", fmt::format("{:.3f} MiB", radiance * mib));
				UI::metric("Schedule + summaries", fmt::format("{:.3f} MiB", (schedule + summary) * mib));
				UI::metric("Total", fmt::format("{:.3f} MiB + {} Bytes / frame",
					(probes + visibility + radiance + schedule + summary) * mib, unsigned(sizeof(WorldProbeFrameInfo))));
			}
		}

		ImGui::SeparatorText("Scheduling");
		int budget = int(s.probesPerFrame);
		if (ImGui::SliderInt("Probes Per Frame##wp", &budget, 0, int(RD::WORLD_PROBE_COUNT)))
			s.probesPerFrame = uint32_t(std::clamp(budget, 0, int(RD::WORLD_PROBE_COUNT)));
		ImGui::SliderFloat("Full Update Ratio##wp", &s.fullUpdateRatio, 0.0f, 1.0f, "%.3f");
		ImGui::SetItemTooltip("Full traces are the only update that refreshes hit (bounce) radiance. Relight only refreshes sky texels.");
		ImGui::SliderFloat("Cascade Priority Falloff##wp", &s.cascadePriorityFalloff, 0.01f, 1.0f, "%.2f");
		ImGui::Checkbox("Quarter Resolution Scroll In##wp", &s.quarterResolutionScrollIn);
		ImGui::SetItemTooltip("16 unique geometry rays per new probe. Turning this off initializes new probes with 64 rays.");
		uint32_t fullBudget = 0u, relightBudget = 0u;
		for (const auto& c : h.cascades) { fullBudget += c.schedule.y; relightBudget += c.schedule.w; }
		ImGui::Text("Regular windows: %u full, %u relight", fullBudget, relightBudget);
		ImGui::Text("Geometry rays <= %u + scroll work", fullBudget * 64u);
		ImGui::Text("Scroll maximum: %u geometry rays", RD::WORLD_PROBE_COUNT * (s.quarterResolutionScrollIn ? 16u : 64u));
		if (fullBudget > 0u)
			ImGui::Text("Full refresh period ~%.0f frames per probe", float(RD::WORLD_PROBE_COUNT) / float(fullBudget));

		ImGui::SeparatorText("Visibility");
		ImGui::DragFloat("Trace Distance##wp", &s.maxTraceDistance, 10.0f, 1.0f, 100000.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
		ImGui::DragFloat("Ray Bias##wp", &s.traceBias, 0.001f, 0.0001f, s.baseSpacing * 0.25f, "%.4f m", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SliderFloat("RG8 Variance Floor##wp", &s.visibilityVariance, 0.000001f, 0.1f, "%.6f", ImGuiSliderFlags_Logarithmic);
		ImGui::SetItemTooltip("Normalized squared-distance variance. Increasing it increases light leaking through walls, into hit irradiance and the radiance cache.");
		ImGui::SliderFloat("Visibility Exponent##wp", &s.visibilityExponent, 1.0f, 128.0f, "%.1f");
		ImGui::SliderFloat("History Weight##wp", &s.skyHistoryWeight, 0.0f, 0.99f, "%.3f");
		ImGui::SetItemTooltip("Per-trace history weight of the sky lobes, bounce lobes and radiance atlas. "
			"Sky and bounce history are dropped when the sky revision changes.");

		ImGui::SeparatorText("Relocation");
		ImGui::Checkbox("Relocate Probes##wp", &s.relocation);
		ImGui::DragFloat("Minimum Frontface Distance##wp", &s.minFrontfaceDistance, 0.01f, 0.001f, 100.0f, "%.3f m", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SliderFloat("Backface Threshold##wp", &s.backfaceThreshold, 0.0f, 1.0f, "%.2f");
		ImGui::SetItemTooltip("Inside when the single-sided backface ratio >= threshold. At 0.25: 16/64 full rays or 4/16 quarter rays. "
			"Double-sided geometry never counts as backface.");
		ImGui::SliderFloat("Return Step##wp", &s.relocationReturnStep, 0.0f, 0.49f, "%.3f x spacing");
		ImGui::SliderFloat("Cell Margin##wp", &s.relocationCellMargin, 0.001f, 0.49f, "%.3f x spacing");
		ImGui::DragFloat("Move Epsilon##wp", &s.relocationMoveEpsilon, 0.001f, 0.00001f, s.baseSpacing * 0.1f, "%.4f m", ImGuiSliderFlags_AlwaysClamp);

		ImGui::SeparatorText("Debug");
		ImGui::Checkbox("Draw Probes##wp", &s.debugDraw);
		const char* cascades[] = { "All", "Cascade 0", "Cascade 1", "Cascade 2", "Cascade 3", "Cascade 4" };
		int cascade = s.debugCascade + 1;
		if (ImGui::Combo("Cascade##wp", &cascade, cascades, IM_ARRAYSIZE(cascades))) s.debugCascade = cascade - 1;
		const char* modes[] = { "Irradiance", "Sky Visibility", "Bounce", "Distance", "State", "Cascade", "Schedule Class" };
		int mode = int(s.debugMode);
		if (ImGui::Combo("View##wp", &mode, modes, IM_ARRAYSIZE(modes))) s.debugMode = uint32_t(mode);
		ImGui::Checkbox("Show Inactive##wp", &s.debugShowInactive);
		ImGui::SliderFloat("Sphere Radius##wp", &s.debugRadius, 0.01f, 0.49f, "%.2f x spacing");
		ImGui::DragFloat("Max Distance##wp", &s.debugMaxDistance, 1.0f, 1.0f, 10000.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SliderFloat("Intensity##wp", &s.debugIntensity, 0.01f, 100.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
		if (s.debugMode == 4u)
		{
			ImGui::TextColored(ImVec4(0.1f, 0.3f, 1, 1), "Blue: never traced / needs full trace");
			ImGui::TextColored(ImVec4(1, 0, 1, 1), "Magenta: inside, escape failed");
			ImGui::TextColored(ImVec4(1, 0.05f, 0.05f, 1), "Red: inactive");
			ImGui::TextColored(ImVec4(1, 0.55f, 0, 1), "Orange: relocated");
			ImGui::TextColored(ImVec4(0, 1, 1, 1), "Cyan overlay: quarter result");
			ImGui::TextColored(ImVec4(0.1f, 1, 0.2f, 1), "Green overlay: updated this frame");
		}
		if (ImGui::Button("Reset Probe Cache##wp")) ui.renderer->RequestWorldProbeReset();
		ImGui::SameLine();
		if (ImGui::Button("Restore Probe Defaults##wp"))
		{
			s = WorldProbeSettings{};
			ui.renderer->RequestWorldProbeReset();
		}
	}

	static void groupReflections(UIContext& ui)
	{
		RD::RenderToggles& dbg = *ui.dbg;
		Profiler& profiler = *ui.profiler;

		auto& rs = profiler.reflectPush;

		UIWidgets::toggleU32("Enable RT Reflections##rtr", &dbg.enableRTReflections);
		rtHitBinningToggleReflections(ui);

		ImGui::SeparatorText("Ray");

		static constexpr uint32_t kReflectFlagScreenTrace = 1u;
		ImGui::CheckboxFlags("Screen Trace##rtr", &rs.flags, kReflectFlagScreenTrace);
		ImGui::SetItemTooltip("Screen-space march before the primary RT ray. Confident hits reuse last frame's resolved color; misses fall back to RT from the original origin.");
		static constexpr uint32_t kReflectFlagEmissionTail = 2u;
		ImGui::CheckboxFlags("Emission Tail##rtr", &rs.flags, kReflectFlagEmissionTail);
		ImGui::SetItemTooltip("When a range-limited ray resolves in the probe cache, trace the rest of the ray for emitters only. Probes store no emission.");
		ImGui::SliderFloat("Reflect Roughness Cutoff##rtr", &rs.reflectRoughnessCutoff, 0.05f, 1.0f);

		int maxBouncesInt = static_cast<int>(rs.maxBounces);
		if (ImGui::SliderInt("Max Bounces##rtr", &maxBouncesInt, 2, 3)) {
			rs.maxBounces = static_cast<uint32_t>(maxBouncesInt);
		}

		int maxReflectLightsInt = static_cast<int>(rs.maxReflectLights);
		if (ImGui::SliderInt("Light Candidates##rtr", &maxReflectLightsInt, 1, 32)) {

			rs.maxReflectLights = static_cast<uint32_t>(maxReflectLightsInt);
		}

		ImGui::SliderFloat("Shadow Skip Threshold##rtr", &rs.shadowSkipThreshold, 0.001f, 0.01f, "%.3f");

		ImGui::SeparatorText("Shadow Rays");
		rtShadowParamsUI(rs.shadow, "rtr", 500.0f);

		ImGui::SeparatorText("Resolve");
		ImGui::SliderFloat("Roughness Fade##rtr", &rs.roughnessFadeStart, 0.0f, 1.0f);
		ImGui::SliderFloat("Ambient Scale##rtr", &rs.ambientScale, 0.0f, 4.0f);

		rs.roughnessFadeStart = std::min(rs.roughnessFadeStart, rs.reflectRoughnessCutoff);

		if ((rs.flags & kReflectFlagScreenTrace) == 0u)
			return;

		ImGui::SeparatorText("Screen Trace Routing");

		ImGui::SliderFloat("Primary Max Roughness##rtrs", &rs.screenMaxRoughness, 0.0f, 1.0f, "%.2f");
		ImGui::SetItemTooltip("Primary pixels above this go RT-only. Clamped to the reflect cutoff.");
		ImGui::SliderFloat("Primary Fade Width##rtrs", &rs.screenRoughnessFade, 0.0f, 0.4f, "%.2f");
		ImGui::SetItemTooltip("Stochastic hand-off to RT below the max. 0 = hard switch.");

		rs.screenMaxRoughness = std::min(rs.screenMaxRoughness, rs.reflectRoughnessCutoff);
		rs.screenRoughnessFade = std::min(rs.screenRoughnessFade, rs.screenMaxRoughness);

		ImGui::SeparatorText("Screen Hit Acceptance");

		ImGui::SliderFloat("Hit Min Roughness##rtrs", &rs.screenHitRoughnessMin, 0.0f, 1.0f, "%.2f");
		ImGui::SetItemTooltip("Dielectric hit surfaces start being accepted here.");
		ImGui::SliderFloat("Hit Min Roughness Metal##rtrs", &rs.screenHitRoughnessMinMetal, 0.0f, 1.0f, "%.2f");
		ImGui::SetItemTooltip("Metal hit surfaces start being accepted here.");
		ImGui::SliderFloat("Hit Roughness Fade##rtrs", &rs.screenHitRoughnessFade, 0.0f, 0.5f, "%.2f");
		ImGui::SetItemTooltip("Width over which acceptance ramps from 0 to 1.");
		ImGui::SliderFloat("View Agreement Cos##rtrs", &rs.screenViewAgreementCos, 0.9f, 0.9999f, "%.4f");
		ImGui::SetItemTooltip("Accept any hit when the ray arrives along the camera's view of it.");
		ImGui::SliderFloat("Edge Fade Pixels##rtrs", &rs.screenEdgeFadePixels, 0.0f, 256.0f, "%.0f");
		ImGui::SetItemTooltip("Screen-border band where hits dither over to RT. Match the RT g-buffer band (96).");
		ImGui::SliderFloat("Reproj Tolerance##rtrs", &rs.screenReprojTolerance, 0.005f, 0.1f, "%.3f");
		ImGui::SliderFloat("Min Facing##rtrs", &rs.screenMinFacing, 0.0f, 0.5f, "%.2f");

		ImGui::SeparatorText("Screen March");

		ImGui::SliderFloat("Max Distance##rtrs", &rs.screenMaxDistance, 1.0f, 200.0f, "%.1f");
		ImGui::SliderFloat("Thickness##rtrs", &rs.screenThickness, 0.005f, 0.5f, "%.3f");
		ImGui::SliderFloat("Thickness Per Meter##rtrs", &rs.screenThicknessPerMeter, 0.0f, 0.05f, "%.4f");
		ImGui::SliderFloat("Start Pixels##rtrs", &rs.screenStartPixels, 0.5f, 4.0f, "%.2f");
		ImGui::SliderFloat("Coarse Step Pixels##rtrs", &rs.screenCoarsePixels, 2.0f, 32.0f, "%.1f");

		int coarseStepsInt = static_cast<int>(rs.screenCoarseSteps);
		if (ImGui::SliderInt("Coarse Steps##rtrs", &coarseStepsInt, 8, 128)) {
			rs.screenCoarseSteps = static_cast<uint32_t>(coarseStepsInt);
		}

		int fineBudgetInt = static_cast<int>(rs.screenFineBudget);
		if (ImGui::SliderInt("Fine Step Budget##rtrs", &fineBudgetInt, 16, 256)) {
			rs.screenFineBudget = static_cast<uint32_t>(fineBudgetInt);
		}
	}

	static void groupVolumetrics(UIContext& ui)
	{
		RD::RenderToggles& dbg = *ui.dbg;
		Profiler& profiler = *ui.profiler;

		auto& fog = profiler.froxelSettings;
		auto& composite = profiler.compositePush;

		UIWidgets::toggleU32("Enable Volumetrics##vol", &dbg.enableVolumetrics);

		if (!dbg.enableVolumetrics) return;

		UI::separatorText("Medium");

		ImGui::SliderFloat("Density##vol", &fog.extinction, 0.0f, 0.05f, "%.5f");
		ImGui::SetItemTooltip("Extinction in 1/m at height 0. Transmittance over d meters is exp(-density * d).");
		ImGui::SliderFloat("Albedo##vol", &fog.albedo, 0.0f, 1.0f, "%.2f");
		ImGui::SetItemTooltip("Scattering / extinction. 1 = no absorption.");
		ImGui::SliderFloat("Ambient Scale##vol", &fog.ambientScale, 0.0f, 1.0f, "%.2f");
		ImGui::SetItemTooltip("Probe ambient in-scatter. Lower it to let direct light carry the volume.");
		ImGui::SliderFloat("Asymmetry Factor##vol", &fog.asymmetryFactor, 0.0f, 0.95f, "%.2f");
		ImGui::SetItemTooltip("HG phase g. Higher values push scattering forward, tightening godrays.");
		ImGui::SliderFloat("Height Falloff##vol", &fog.heightFalloff, 0.0f, 0.1f, "%.3f");

		UI::separatorText("Local Lights");

		ImGui::SliderFloat("Light Intensity##vol", &fog.localLightIntensity, 0.0f, 4.0f, "%.2f");
		ImGui::SetItemTooltip("Contribution of clustered local lights to the fog volume. 0 skips the cluster walk entirely.");
		UIWidgets::toggleU32("RT Local Light Shadows##vol", &fog.localLightShadows);
		ImGui::SetItemTooltip("One stochastic shadow ray per lit froxel, resolved by froxel history.");

		UI::separatorText("Volume");

		float froxelNear = fog.froxelClips.x;
		float froxelFar = fog.froxelClips.y;

		bool clipsChanged = false;
		clipsChanged |= ImGui::SliderFloat("Fog Near##vol", &froxelNear, 0.1f, 5.0f, "%.2f");
		ImGui::SetItemTooltip("Front of the froxel grid. Raising it gains slice density everywhere.");
		clipsChanged |= ImGui::SliderFloat("Fog Far##vol", &froxelFar, 20.0f, 400.0f, "%.0f");
		ImGui::SetItemTooltip("Back of the froxel grid. Fog stops accumulating past this distance.");

		if (clipsChanged)
		{
			froxelFar = std::max(froxelFar, froxelNear + 1.0f);

			fog.froxelClips = glm::vec2(froxelNear, froxelFar);
			composite.froxelClips = fog.froxelClips;
		}

		{
			const float ratio = froxelFar / std::max(froxelNear, 1e-4f);
			const float sliceRatio = std::pow(ratio, 1.0f / float(RD::FROXEL_GRID_Z));

			UI::MetricTable table("FroxelVolume");
			if (table) {
				UI::metric("Grid", fmt::format("{} x {} x {}",
					RD::FROXEL_GRID_X, RD::FROXEL_GRID_Y, RD::FROXEL_GRID_Z));
				UI::metric("Depth Ratio", fmt::format("{:.1f}x", ratio));
				UI::metric("Slice Step", fmt::format("{:.3f}x", sliceRatio),
					(sliceRatio > 1.15f) ? Style::WARN : Style::MUTED);
			}
		}

		UI::separatorText("Volumetric Shadow");

		auto& shadowControl = World::GetScene().GetShadowControls();

		ImGui::SliderFloat("Refresh Interval##volsm", &shadowControl.volShadowRefreshIntervalMs, 0.0f, 100.0f, "%.1f ms");
		ImGui::SetItemTooltip("Time between forced redraws. 0 redraws every frame. Camera, sun or range changes still force a redraw.");

		ImGui::SliderFloat(
			"Max Distance##volsm",
			&shadowControl.volShadowDistance,
			8.0f,
			fog.froxelClips.y,
			"%.0f m");
		ImGui::SetItemTooltip("Range covered by the volumetric shadow map. Froxels past it fall back to the CSM.");

		//{
		//	const auto& volShadowInfo = World::GetScene().GetVolumetricShadowInfo();

		//	UI::MetricTable table("VolShadow");
		//	if (table)
		//	{
		//		UI::metric("Texel", fmt::format("{:.1f} cm", volShadowInfo.params.y * 100.0f));
		//		UI::metric("State", dbg.volShadowRefresh != 0u ? "Refreshed" : "Cached");
		//	}
		//}

		UI::separatorText("Temporal");

		ImGui::SliderFloat("History Weight##vol", &fog.historyWeight, 0.80f, 0.98f, "%.2f");
		ImGui::SetItemTooltip("Fraction of the reprojected volume kept per frame. Higher is smoother but lags faster motion.");
		ImGui::SliderFloat("Slice Jitter##vol", &fog.jitterStrength, 0.0f, 1.0f, "%.2f");
		ImGui::SetItemTooltip("Per-frame offset of sample depth within each slice. Needs history weight to resolve.");
	}

	static void groupAtmosphereSky(UIContext& ui)
	{
		auto& sky = ui.profiler->atmosphereSkySettings;

		UI::separatorText("Scattering");

		ImGui::SliderFloat(
			"Mie Scattering Albedo##sky",
			&sky.mieAlbedo,
			0.0f, 1.0f,
			"%.2f");

		ImGui::SliderFloat(
			"Mie Asymmetry##sky",
			&sky.mieG,
			0.0f, 0.95f,
			"%.2f");

		UI::separatorText("Ground");

		ImGui::ColorEdit3(
			"Ground Albedo##sky",
			&sky.ground.x,
			ImGuiColorEditFlags_Float | ImGuiColorEditFlags_NoInputs);

		ImGui::SetItemTooltip(
			"Lambertian planet albedo for the sky-view bottom boundary. "
			"0.1 water or dark rock, 0.3 neutral, 0.4+ sand or snow.");

		UI::separatorText("Quality");

		int samples = static_cast<int>(sky.viewSamples);

		if (ImGui::SliderInt(
			"Sky View Samples##sky",
			&samples,
			16, 256))
		{
			sky.viewSamples = static_cast<uint32_t>(samples);
		}

		UI::separatorText("World Placement");

		ImGui::DragFloat3(
			"Sea Level Origin##sky",
			&sky.seaLevelOrigin.x,
			1.0f);

		ImGui::DragFloat(
			"World To Kilometers##sky",
			&sky.worldToKm,
			0.00001f,
			0.000001f, 1.0f,
			"%.6f",
			ImGuiSliderFlags_AlwaysClamp);

		ImGui::SetItemTooltip(
			"For world meters use 0.001. "
			"Keep the camera above the bottom sphere and inside the atmosphere.");
	}

	static void groupAtmosphere(UIContext& ui)
	{
		auto& settings = ui.profiler->atmosphereSettings;
		auto& p = settings.parameters;

		UI::separatorText("Atmospheric Medium");
		ImGui::TextUnformatted("Transport distances: km. Extinction coefficients: 1/km.");

		ImGui::SliderFloat3("Rayleigh Extinction##atm", &p.rayleigh.x, 0.0f, 0.1f, "%.6f");
		ImGui::SliderFloat("Rayleigh Scale Height##atm", &p.rayleigh.w, 0.1f, 20.0f, "%.2f km");
		ImGui::SliderFloat3("Mie Extinction##atm", &p.mie.x, 0.0f, 0.1f, "%.6f");
		ImGui::SetItemTooltip("Total aerosol extinction: scattering plus absorption. Phase does not affect transmittance.");
		ImGui::SliderFloat("Mie Scale Height##atm", &p.mie.w, 0.1f, 10.0f, "%.2f km");

		UI::separatorText("Absorption Layer");
		ImGui::SliderFloat3("Absorption Extinction##atm", &p.absorption.x, 0.0f, 0.01f, "%.6f");
		ImGui::SliderFloat("Absorption Density##atm", &p.absorption.w, 0.0f, 4.0f, "%.2f");
		ImGui::SliderFloat("Layer Center##atm", &p.geometry.z, 0.0f, p.geometry.y, "%.1f km");
		ImGui::SliderFloat("Layer Half Width##atm", &p.geometry.w, 0.1f, 50.0f, "%.1f km");
		ImGui::SetItemTooltip("Triangular density profile. Zero beyond center +/- half width.");

		UI::separatorText("Planet");
		ImGui::SliderFloat("Planet Radius##atm", &p.geometry.x, 100.0f, 10000.0f, "%.1f km");
		ImGui::SliderFloat("Atmosphere Thickness##atm", &p.geometry.y, 1.0f, 200.0f, "%.1f km");

		UI::separatorText("Integration");
		int samples = static_cast<int>(p.integration.x);
		if (ImGui::SliderInt("Integration Samples##atm", &samples, 32, 1024))
			p.integration.x = static_cast<uint32_t>(samples);
		ImGui::SetItemTooltip("LUT rebuild only. Camera, sun direction and exposure changes do not rebuild it.");
		if (ImGui::Button("Reset Medium##atm"))
			p = AtmosphereParameters{};
		SanitizeAtmosphere(p);
	}

	static void groupCelestial(UIContext& ui)
	{
		Profiler& profiler = *ui.profiler;
		auto& celestial = profiler.celestialSettings;
		auto& sky = profiler.atmosphereSkySettings;
		const auto& scene = World::GetScene().GetSceneData();

		const ImGuiColorEditFlags colorFlags =
			ImGuiColorEditFlags_HDR |
			ImGuiColorEditFlags_Float |
			ImGuiColorEditFlags_DisplayRGB |
			ImGuiColorEditFlags_InputRGB;

		UI::separatorText("Time & Place");

		ImGui::SliderFloat("Time of Day##cel", &celestial.timeOfDayHours, 0.0f, 24.0f, "%.2f h", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SliderFloat("Day Cycle Speed##cel", &celestial.dayCycleHoursPerSecond, 0.0f, 0.5f, "%.4f h/s");
		ImGui::SliderFloat("Latitude##cel", &celestial.latitudeDegrees, -89.0f, 89.0f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);

		ImGui::SliderFloat("Sun Declination##cel", &celestial.sunDeclinationDegrees, -23.44f, 23.44f, "%.2f deg", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("Season. +23.44 = northern summer solstice, 0 = equinox, -23.44 = northern winter solstice.");

		static float northHeadingDeg = 0.0f;
		{
			const glm::vec3 north = glm::vec3(celestial.northDirection.x, 0.0f, celestial.northDirection.z);

			if (glm::dot(north, north) > 1e-8f)
			{
				northHeadingDeg = glm::degrees(std::atan2(north.x, -north.z));
				if (northHeadingDeg < 0.0f)
					northHeadingDeg += 360.0f;
			}
		}

		if (ImGui::SliderFloat("North Heading##cel", &northHeadingDeg, 0.0f, 360.0f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp))
		{
			const float heading = glm::radians(northHeadingDeg);
			celestial.northDirection = glm::vec3(std::sin(heading), 0.0f, -std::cos(heading));
		}
		ImGui::SetItemTooltip("Rotates the whole sky around world Y. 0 = north along -Z. Sets where the sun rises and sets.");

		ImGui::SliderFloat("Lunar Elongation##cel", &celestial.lunarElongationDegrees, 0.0f, 360.0f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("0 = new moon, 90 = first quarter, 180 = full moon, 270 = last quarter.");

		UI::separatorText("Sun");

		ImGui::ColorEdit3("Sun Tint##cel", glm::value_ptr(celestial.sunTint), colorFlags);
		ImGui::SetItemTooltip("Linear RGB. Normalized to unit luminance; intensity is Sun Illuminance.");

		ImGui::SliderFloat("Sun Illuminance##cel", &celestial.sunIlluminanceLux, 1.0f, 150000.0f, "%.0f lux", ImGuiSliderFlags_Logarithmic);

		ImGui::SliderFloat("Angular Radius##cel", &sky.sunAngularRadiusDeg, 0.05f, 4.0f, "%.4f deg", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("Disc radiance adjusts with area to preserve illuminance.");

		ImGui::SliderFloat("Aureole Weight##cel", &sky.aureoleWeight, 0.0f, 16.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
		ImGui::SetItemTooltip("Narrow aerosol forward lobe around the disc. Scales with the Mie column, so it grows toward the horizon.");

		ImGui::SliderFloat("Aureole G##cel", &sky.aureoleG, 0.85f, 0.995f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("Higher = tighter glow hugging the disc.");

		if (ImGui::TreeNode("Solar Scale##cel"))
		{
			ImGui::DragFloat("Multiplier##cel", &sky.solarIntensityScale, 0.01f, 0.0f, 100.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SetItemTooltip("Atmosphere-side multiplier. Also scales the moon when it is the primary light; keep at 1.");
			ImGui::TreePop();
		}

		UI::separatorText("Moon");

		ImGui::SliderFloat("Moon Disc Exposure##cel", &celestial.moonDiscExposureTarget, 0.0f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("Visual only. Pre-exposed brightness of the full-moon disc so crater detail survives the tonemap. 0 = physical (clips white at night).");

		ImGui::ColorEdit3("Moon Tint##cel", glm::value_ptr(celestial.moonTint), colorFlags);
		ImGui::SliderFloat("Full Moon Illuminance##cel", &celestial.fullMoonIlluminanceLux, 0.01f, 2.0f, "%.3f lux", ImGuiSliderFlags_Logarithmic);

		ImGui::SliderFloat("Handoff Elevation##cel", &celestial.handoffElevationDegrees, -6.0f, 0.0f, "%.1f deg");
		ImGui::SetItemTooltip("Sun elevation where the shadow-casting light swaps to the moon. Keep below 0 so direct sun is already gone.");

		ImGui::SliderFloat("Moon Fade Range##cel", &celestial.moonFadeRangeDegrees, 0.5f, 12.0f, "%.1f deg");

		UI::separatorText("Night Sky");

		ImGui::SliderFloat("Star Brightness##cel", &celestial.starBrightness, 0.0f, 10.0f, "%.2f");
		ImGui::SliderFloat("Star Magnitude Limit##cel", &celestial.starMagnitudeLimit, 3.0f, 8.0f, "%.1f");
		ImGui::SliderFloat("Airglow##cel", &celestial.airglowRadiance, 0.00001f, 0.005f, "%.5f nits", ImGuiSliderFlags_Logarithmic);

		UI::separatorText("State");

		auto elevationDeg = [](const glm::vec4& direction)
			{
				return glm::degrees(std::asin(glm::clamp(direction.y, -1.0f, 1.0f)));
			};

		auto azimuthDeg = [](const glm::vec4& direction)
			{
				float azimuth = glm::degrees(std::atan2(direction.z, direction.x));
				return azimuth < 0.0f ? azimuth + 360.0f : azimuth;
			};

		const bool moonIsPrimary =
			glm::dot(glm::vec3(scene.sunlightDirection), glm::vec3(scene.celestialSunDirection)) < 0.9999f;

		UI::MetricTable table("CelestialState");
		if (table)
		{
			UI::metric("Sun", fmt::format("az {:.1f}  el {:.1f}",
				azimuthDeg(scene.celestialSunDirection), elevationDeg(scene.celestialSunDirection)));
			UI::metric("Moon", fmt::format("az {:.1f}  el {:.1f}",
				azimuthDeg(scene.moonDirection), elevationDeg(scene.moonDirection)));
			UI::metric("Primary light", moonIsPrimary ? "Moon" : "Sun",
				moonIsPrimary ? Style::ACCENT : Style::MUTED);
			UI::metric("Primary illuminance", fmt::format("{:.4g} lux", scene.sunlightColor.w));
		}
	}

	static void groupToneMapping(UIContext& ui)
	{
		Profiler& profiler = *ui.profiler;
		auto& luma = profiler.lumaExposureSettings;

		bool manual = luma.manualExposure != 0u;
		if (ImGui::Checkbox("Manual Exposure##tm", &manual))
			luma.manualExposure = manual ? 1u : 0u;

		ImGui::BeginDisabled(!manual);
		ImGui::SliderFloat("EV100##tm", &luma.manualEV100, -4.0f, 17.0f, "%.1f");
		ImGui::EndDisabled();

		ImGui::BeginDisabled(manual);
		ImGui::SliderFloat("Adapt Up##tm", &luma.adaptSpeedUp, 0.1f, 5.0f, "%.2f");
		ImGui::SliderFloat("Adapt Down##tm", &luma.adaptSpeedDown, 0.1f, 5.0f, "%.2f");
		ImGui::EndDisabled();

		ImGui::SliderFloat("Compensation##tm", &luma.exposureCompensation, -3.0f, 3.0f, "%.2f");
		ImGui::SliderFloat("Min EV100##tm", &luma.minEV100, -8.0f, 10.0f, "%.1f");
		ImGui::SliderFloat("Max EV100##tm", &luma.maxEV100, 8.0f, 20.0f, "%.1f");

		UI::separatorText("Night Adaptation");

		ImGui::SliderFloat("Night Compensation##tm", &luma.nightCompensation, 0.0f, 4.0f, "%.2f EV");
		ImGui::SetItemTooltip("Stops of darkening applied at or below Night EV100. Positive darkens.");

		ImGui::SliderFloat("Night EV100##tm", &luma.nightEV100, -8.0f, 4.0f, "%.1f");
		ImGui::SliderFloat("Day EV100##tm", &luma.dayEV100, 0.0f, 12.0f, "%.1f");

		ImGui::SliderFloat("Purkinje Shift##tm", &profiler.debugToggles.purkinjeStrength, 0.0f, 1.0f, "%.2f");
		ImGui::SetItemTooltip("Rod-vision blue shift at low absolute luminance.");
	}

	static void groupBloom(UIContext& ui)
	{
		RD::RenderToggles& dbg = *ui.dbg;
		Profiler& profiler = *ui.profiler;

		UIWidgets::toggleU32("Enable Bloom##post", &dbg.enableBloom);

		if (!dbg.enableBloom) return;

		auto& bloom = profiler.bloomPush;
		ImGui::SliderFloat("Bloom Intensity", &profiler.debugToggles.bloomIntensity, 0.001f, 0.1f, "%.3f");
		ImGui::SliderFloat("Bloom Threshold", &bloom.bloomThreshold, 0.1f, 20.0f, "%.2f");
		ImGui::SliderFloat("Bloom Knee", &bloom.bloomKnee, 0.01f, 5.0f, "%.2f");

		ImGui::SliderFloat("Area Ceiling##bloom", &bloom.bloomAreaCeiling, 0.1f, 20.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
		ImGui::SetItemTooltip("Luminance shoulder on deep bloom mips. Large saturated regions (daylight through openings, skyline) are capped; compact emissives dilute below it. Lower = stronger limiting.");

		int areaStartMip = int(bloom.bloomAreaStartMip);
		if (ImGui::SliderInt("Area Start Mip##bloom", &areaStartMip, 0, 8))
			bloom.bloomAreaStartMip = uint32_t(areaStartMip);
		ImGui::SetItemTooltip("First mip the area limiter ramps in on (full strength one mip later). Lower also tightens near-field glow around openings and the sun disc.");
	}

	static void groupChromaticAberration(UIContext& ui)
	{
		RD::RenderToggles& dbg = *ui.dbg;
		Profiler& profiler = *ui.profiler;

		auto& caSettings = profiler.caPush;

		UIWidgets::toggleU32("Enable Chromatic Aberration##post", &dbg.enableChromaticAberration);

		ImGui::BeginDisabled(dbg.enableChromaticAberration == 0);

		ImGui::SliderFloat("Shift##post_ca", &caSettings.maxShiftPixels, 0.0f, 8.0f, "%.2f px");
		ImGui::SliderFloat("Distortion##post_ca", &caSettings.distortionAmount, 0.0f, 0.30f, "%.3f");
		ImGui::SliderFloat("Falloff##post_ca", &caSettings.falloffExponent, 1.0f, 6.0f, "%.2f");

		int taps = int(caSettings.maxTaps);
		if (ImGui::SliderInt("Max Taps##post_ca", &taps, 3, 16))
			caSettings.maxTaps = uint32_t(taps);

		ImGui::EndDisabled();
	}

	static void groupLensFlare(UIContext& ui)
	{
		RD::RenderToggles& dbg = *ui.dbg;
		Profiler& profiler = *ui.profiler;

		auto& lf = profiler.lensFlareSettings;

		constexpr ImGuiSliderFlags kClamp = ImGuiSliderFlags_AlwaysClamp;
		constexpr ImGuiSliderFlags kLog = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic;

		UIWidgets::toggleU32("Enable Lens Flare##post", &dbg.enableLensFlare);

		UI::separatorText("Source");
		ImGui::SliderFloat("Intensity##lf", &lf.brightIntensity, 0.0f, 4.0f, "%.2f", kClamp);

		ImGui::SliderFloat("Source Min Luminance##lf", &lf.sourceMinLuminance, 0.0f, 1.0e8f, "%.0f nits", kLog);
		ImGui::SetItemTooltip("Absolute luminance the primary light's disc must exceed to flare. 0 disables the gate.");

		ImGui::SliderFloat("Source Knee##lf", &lf.sourceLuminanceKnee, 0.05f, 4.0f, "%.2f", kClamp);
		ImGui::SetItemTooltip("Flare reaches full strength at Min Luminance * (1 + Knee).");

		ImGui::SliderFloat("Disc Coverage Max##lf", &lf.discCoverageMax, 0.02f, 0.6f, "%.3f", kLog);
		ImGui::SetItemTooltip("Caps the on-screen disc radius estimate. Raise for narrow FOV or large discs; lower if bright sky inflates it.");

		{
			const auto& scene = World::GetScene().GetSceneData();

			const float sunSin = std::sin(std::max(scene.atmosphereSun.x, 1e-5f));
			const float sunDiscNits =
				scene.celestialSunColor.w * scene.atmosphereSun.y /
				(glm::pi<float>() * sunSin * sunSin);

			const float moonSin = std::sin(std::max(scene.moonDirection.w, 1e-5f));
			const float moonDiscNits =
				scene.nightSky.x /
				(glm::pi<float>() * moonSin * moonSin);

			const bool sunPasses = lf.sourceMinLuminance <= 0.0f || sunDiscNits > lf.sourceMinLuminance;
			const bool moonPasses = lf.sourceMinLuminance <= 0.0f || moonDiscNits > lf.sourceMinLuminance;

			UI::MetricTable table("FlareSources");
			if (table)
			{
				UI::metric("Sun disc", fmt::format("{:.3g} nits", sunDiscNits), sunPasses ? Style::GOOD : Style::BAD);
				UI::metric("Moon disc", fmt::format("{:.3g} nits", moonDiscNits), moonPasses ? Style::WARN : Style::MUTED);
			}

			ImGui::TextDisabled("Before atmospheric transmittance; low sun is dimmer.");
		}

		UI::separatorText("Source Glow");

		ImGui::SliderFloat("Glow Strength##lfglow", &lf.glowStrength, 0.0f, 4.0f, "%.2f", kClamp);
		ImGui::SliderFloat("Inner Radius##lfglow", &lf.glowInnerRadius, 0.001f, 0.1f, "%.4f", kLog);
		ImGui::SetItemTooltip("Exponential skirt measured from the disc rim. Bridges the disc into the rays.");
		ImGui::SliderFloat("Inner Weight##lfglow", &lf.glowInnerWeight, 0.0f, 2.0f, "%.2f", kClamp);
		ImGui::SliderFloat("Outer Radius##lfglow", &lf.glowOuterRadius, 0.01f, 0.5f, "%.3f", kLog);
		ImGui::SetItemTooltip("Long 1/(1+x^2) veiling glare. Overlaps with bloom; keep weight low if bloom is strong.");
		ImGui::SliderFloat("Outer Weight##lfglow", &lf.glowOuterWeight, 0.0f, 0.5f, "%.3f", kClamp);

		UI::separatorText("Halo");

		ImGui::SliderFloat("Inner Radius##lf", &lf.ringInnerRadius, 0.0f, 0.45f, "%.4f", kClamp);
		ImGui::SliderFloat("Outer Radius##lf", &lf.ringOuterRadius, 0.005f, 0.60f, "%.4f", kClamp);
		lf.ringOuterRadius = std::max(lf.ringOuterRadius, lf.ringInnerRadius + 0.005f);

		ImGui::SliderFloat("Halo Opacity##lf", &lf.haloOpacity, 0.0f, 1.0f, "%.3f", kClamp);
		ImGui::SliderFloat("Anisotropy##lf", &lf.haloAnisotropy, 0.0f, 1.0f, "%.2f", kClamp);
		ImGui::SliderFloat("Chroma##lf", &lf.chromaStrength, 0.0f, 1.0f, "%.2f", kClamp);
		ImGui::SliderFloat("Squeeze##lf", &lf.haloSqueeze, 1.0f, 3.0f, "%.2f", kClamp);
		ImGui::SliderFloat("Angle Gain##lf", &lf.haloAngleGain, 0.0f, 6.0f, "%.2f", kClamp);

		UI::separatorText("Ghosts");

		ImGui::SliderFloat("Ghost Strength##lf", &lf.ghostStrength, 0.0f, 0.35f, "%.3f", kLog);
		ImGui::SliderFloat("Ghost Spacing##lf", &lf.ghostSpacing, 0.4f, 1.8f, "%.2f", kClamp);

		UI::separatorText("Starburst");

		int blades = static_cast<int>(lf.starburstBlades + 0.5f);
		if (ImGui::SliderInt("Blades##lf", &blades, 3, 16))
			lf.starburstBlades = static_cast<float>(blades);

		ImGui::SliderFloat("Burst Intensity##lf", &lf.starburstIntensity, 0.0f, 2.0f, "%.2f", kClamp);
		ImGui::SliderFloat("Burst Length##lf", &lf.starburstLength, 0.01f, 0.50f, "%.3f", kLog);
		ImGui::SliderFloat("Burst Width##lf", &lf.starburstWidth, 0.005f, 0.25f, "%.3f", kLog);
		ImGui::SliderFloat("Burst Rotation##lf", &lf.starburstRotation, -4.0f, 4.0f, "%.2f", kClamp);

		ImGui::SliderFloat("Rim Start##lf", &lf.starRimStart, 0.0f, 2.0f, "%.2f", kClamp);
		ImGui::SetItemTooltip("Disc radii where rays begin fading in. Below 1 pushes rays into the disc.");
		ImGui::SliderFloat("Rim End##lf", &lf.starRimEnd, 0.05f, 3.0f, "%.2f", kClamp);
		lf.starRimEnd = std::max(lf.starRimEnd, lf.starRimStart + 0.05f);

		UI::separatorText("Anamorphic Streak");

		ImGui::SliderFloat("Streak Strength##lf", &lf.streakStrength, 0.0f, 1.0f, "%.2f", kClamp);
		ImGui::SliderFloat("Streak Width##lf", &lf.streakWidth, 0.002f, 0.08f, "%.4f", kLog);
		ImGui::SliderFloat("Streak Length##lf", &lf.streakLength, 0.02f, 0.60f, "%.3f", kLog);

		ImGui::SliderFloat("Tail Weight##lf", &lf.streakTailWeight, 0.0f, 1.0f, "%.2f", kClamp);
		ImGui::SliderFloat("Tail Decay##lf", &lf.streakTailDecay, 0.02f, 1.0f, "%.3f", kLog);
		ImGui::SetItemTooltip("Tail falloff relative to the core. Lower is longer.");

		ImGui::SliderFloat("Disc Width##lf", &lf.streakDiscWidth, 0.0f, 2.0f, "%.2f", kClamp);
		ImGui::SetItemTooltip("Streak core thickness as a fraction of disc radius. 0 keeps a hairline through the disc.");
		ImGui::SliderFloat("Disc Taper##lf", &lf.streakDiscTaper, 0.5f, 16.0f, "%.2f", kLog);
		ImGui::SetItemTooltip("Disc radii over which the core thins back to Streak Width.");

		UI::separatorText("Occlusion");

		ImGui::SliderFloat("Radius (px)##lf", &lf.occlusionRadiusPixels, 1.0f, 64.0f, "%.1f", kClamp);
		ImGui::SliderFloat("Depth Bias##lf", &lf.occlusionDepthBias, 0.0f, 5.0f, "%.3f", kClamp);
		ImGui::SliderFloat("Fade (world)##lf", &lf.occlusionFade, 0.5f, 2000.0f, "%.1f", kLog);
		ImGui::SliderFloat("TAA Jitter Scale##lf", &lf.sunJitterScale, 0.0f, 1.0f, "%.2f", kClamp);
	}

	static void groupCullingDebug(UIContext& ui)
	{
		RD::RenderToggles& dbg = *ui.dbg;

		UIWidgets::toggleU32("Disable Occlusion Culling##rt", &dbg.disableOcclusionCull);
	}

	//static void groupGIDebug(UIContext& ui)
	//{
	//	ImGui::Checkbox("Disable RTGI##gidbg", &s_rtgiDisabled);
	//	ImGui::SetItemTooltip("Falls back to probe sky diffuse only, with no indirect bounce.");
	//	enforceGIMode(*ui.dbg);
	//}

	static void groupDebugDraw(UIContext& ui)
	{
		RD::RenderToggles& dbg = *ui.dbg;
		Profiler& profiler = *ui.profiler;

		UIWidgets::toggleU32("Show Opaque OBB##pipes", &dbg.showOpaqueOBBs);
		UIWidgets::toggleU32("Show Transparent OBB##pipes", &dbg.showTransparentOBBs);

		ImGui::Checkbox("Show Wireframe", &profiler.enableWireframeView);
	}

	// Returns why a view can't show live data right now, or nullptr when it can.
	static const char* debugViewBlockReason(RD::DebugViewRequirement requirement, const RD::RenderToggles& dbg)
	{
		const bool rtShadowFilter = RD::IsRTSunShadowFilter(dbg.sunShadowFilter);
		const bool noCascades = rtShadowFilter && dbg.rtShadowNearDistance <= 0.0f;
		const bool hasRTInstances = dbg.activeRTInstances > 0u;

		switch (requirement)
		{
		case RD::DebugViewRequirement::RasterShadows:
			if (!dbg.enableShadows) return "Sun shadows are off.";
			if (noCascades) return "Sun shadows are ray traced (no cascades).";
			return nullptr;

		case RD::DebugViewRequirement::RTShadows:
			if (!dbg.enableShadows) return "Sun shadows are off.";
			if (!rtShadowFilter) return "Sun shadow filter is not ray traced.";
			if (!hasRTInstances) return "No ray-traced instances in the scene.";
			return nullptr;

		case RD::DebugViewRequirement::RTGI:
			if (dbg.giMode != static_cast<uint32_t>(RD::GIMethod::RTGI)) return "RTGI is disabled.";
			if (!hasRTInstances) return "No ray-traced instances in the scene.";
			return nullptr;

		case RD::DebugViewRequirement::RTReflections:
			if (!dbg.enableRTReflections) return "RT reflections are off.";
			if (!hasRTInstances) return "No ray-traced instances in the scene.";
			return nullptr;

		case RD::DebugViewRequirement::RTLights:
			if (!hasRTInstances) return "No ray-traced instances in the scene.";
			return nullptr;

		default:
			return nullptr;
		}
	}

	static void drawDebugViewDisplaySettings(RD::DebugViewDisplay display, DebugViewPush& push)
	{
		constexpr ImGuiSliderFlags kClamp = ImGuiSliderFlags_AlwaysClamp;
		constexpr ImGuiSliderFlags kLog = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic;

		switch (display)
		{
		case RD::DebugViewDisplay::LightRadiance:
		{
			float exposureStops = std::log2(push.displayExposure);
			if (ImGui::SliderFloat("Exposure##dbglights", &exposureStops, -8.0f, 8.0f, "%+.1f EV", kClamp)) {
				push.displayExposure = std::exp2(exposureStops);
			}
			ImGui::SetItemTooltip("Relative to scene exposure. Tonemapped with the same GT curve as the final image.");

			ImGui::SameLine();
			if (ImGui::SmallButton("Reset##dbglightsexp")) {
				push.displayExposure = 1.0f;
			}

			UIWidgets::sliderU32("Samples##dbglights", &push.lightSamples, 1u, 64u);
			ImGui::SetItemTooltip("Independent RIS estimates averaged per pixel. 1 shows the per-hit noise GI sees.");
			UIWidgets::sliderU32("Candidates##dbglights", &push.lightCandidates, 1u, 32u);
			ImGui::SetItemTooltip("Candidates per estimate. Match Light Candidates in RTGI to see what GI hits get.");
			break;
		}

		case RD::DebugViewDisplay::Radiance:
		{
			float exposureStops = std::log2(push.displayExposure);
			if (ImGui::SliderFloat("Exposure##dbgview", &exposureStops, -8.0f, 8.0f, "%+.1f EV", kClamp)) {
				push.displayExposure = std::exp2(exposureStops);
			}
			ImGui::SetItemTooltip("Relative to scene exposure. Tonemapped with the same GT curve as the final image.");

			ImGui::SameLine();
			if (ImGui::SmallButton("Reset##dbgviewexp")) {
				push.displayExposure = 1.0f;
			}
			break;
		}

		case RD::DebugViewDisplay::Distance:
			ImGui::SliderFloat("Range##dbgview", &push.hitDistanceRange, 0.25f, 200.0f, "%.2f m", kLog);
			ImGui::SetItemTooltip("Distance mapped to the top of the heat ramp.");
			break;

		case RD::DebugViewDisplay::Motion:
			ImGui::SliderFloat("Full Scale##dbgview", &push.motionFullScalePixels, 0.5f, 128.0f, "%.1f px", kLog);
			ImGui::SetItemTooltip("Pixels of motion shown at full brightness.");
			break;

		default:
			ImGui::TextDisabled("No display settings.");
			break;
		}
	}

	static void groupDebugViews(UIContext& ui)
	{
		RD::RenderToggles& dbg = *ui.dbg;
		Profiler& profiler = *ui.profiler;

		// Fall back to the final image if the active view lost its producer.
		for (const RD::DebugViewEntry& entry : RD::DEBUG_VIEW_TABLE)
		{
			if (static_cast<uint32_t>(entry.view) == dbg.debugView &&
				debugViewBlockReason(entry.requirement, dbg) != nullptr)
			{
				dbg.debugView = static_cast<uint32_t>(RD::DebugView::Off);
				break;
			}
		}

		const RD::DebugViewEntry* activeEntry = &RD::DEBUG_VIEW_TABLE[0];
		RD::DebugViewGroup currentGroup = RD::DebugViewGroup::None;

		for (const RD::DebugViewEntry& entry : RD::DEBUG_VIEW_TABLE)
		{
			const uint32_t viewIndex = static_cast<uint32_t>(entry.view);
			const bool isSelected = (dbg.debugView == viewIndex);
			const char* blockReason = debugViewBlockReason(entry.requirement, dbg);

			if (isSelected) {
				activeEntry = &entry;
			}

			if (entry.group != currentGroup)
			{
				if (currentGroup != RD::DebugViewGroup::None) {
					ImGui::Unindent();
				}

				currentGroup = entry.group;
				UI::separatorText(RD::DebugViewGroupLabel(currentGroup));
				ImGui::Indent();
			}

			const std::string label = fmt::format("{}##dbgview{}", entry.label, viewIndex);

			{
				UI::DisabledScope disabled(blockReason != nullptr);

				if (ImGui::Selectable(label.c_str(), isSelected, ImGuiSelectableFlags_AllowOverlap)) {
					dbg.debugView = viewIndex;
				}
			}

			if (blockReason != nullptr) {
				ImGui::SetItemTooltip("%s\n%s", entry.tooltip, blockReason);
			}
			else {
				ImGui::SetItemTooltip("%s", entry.tooltip);
			}

			if (RD::DebugViewResolvesThroughTAA(viewIndex))
			{
				ImGui::SameLine();
				UI::textRightAligned("TAA", &Style::ACCENT);
			}
			else if (RD::DebugViewNeedsLitFrame(viewIndex))
			{
				ImGui::SameLine();
				UI::textRightAligned("lit", &Style::MUTED);
			}
		}

		if (currentGroup != RD::DebugViewGroup::None) {
			ImGui::Unindent();
		}

		if (activeEntry->view == RD::DebugView::Off) {
			return;
		}

		UI::separatorText("Display");

		ImGui::TextColored(Style::ACCENT, "%s", activeEntry->label);
		ImGui::SameLine();
		const char* viewPath = "(fast path)";
		if (RD::DebugViewResolvesThroughTAA(dbg.debugView)) {
			viewPath = "(full frame, resolved through TAA)";
		}
		else if (RD::DebugViewNeedsLitFrame(dbg.debugView)) {
			viewPath = "(full frame, drawn after TAA)";
		}
		ImGui::TextDisabled("%s", viewPath);

		drawDebugViewDisplaySettings(activeEntry->display, profiler.debugViewPush);
	}

	static void groupGIShadowState(UIContext& ui)
	{
		const GIShadowMap& giShadow = World::GetScene().GetGIShadowMap();
		const GIShadowInfoGPU& info = giShadow.GetGPUInfo();

		uint32_t validTiles = 0u;
		for (const GIShadowTileGPU& tile : info.tiles)
		{
			validTiles += (tile.originWS.w > 0.0f) ? 1u : 0u;
		}

		UI::MetricTable table("GIShadowState");
		if (table)
		{
			UI::metric("Enabled (params.w)", info.params.w > 0.0f ? "yes" : "no",
				info.params.w > 0.0f ? Style::GOOD : Style::BAD);
			UI::metric("Tile world size", fmt::format("{:.2f} m", info.params.x));
			UI::metric("Texel world size", fmt::format("{:.3f} m", info.params.y));
			UI::metric("Valid tiles", fmt::format("{} / {}", validTiles, RD::GI_SHADOW_TILE_COUNT));
			UI::metric("RT instances", fmt::format("{}", ui.dbg->activeRTInstances));
		}
	}

	static void groupPanels(UIContext& ui)
	{
		RD::RenderToggles& dbg = *ui.dbg;
		Profiler& profiler = *ui.profiler;

		ImGui::Checkbox("Shader Editor##panels", &profiler.enableShaderEditor);

		ImGui::TextDisabled("Shader editor hides with this window (TAB).");
	}

	// -------------------------------------------------------------------------
	// Category tables. Adding a control block is one row here; moving one
	// between categories is a cut and paste of that row.
	// -------------------------------------------------------------------------
	static const ControlGroup RENDER_GROUPS[] = {
		{ "Panels",                    &groupPanels,         false },
		{ "Execution / Async Compute", &groupAsyncCompute, false },
		{ "Anti-Aliasing & Sharpness", &groupAntiAliasing,  false },
		{ "Transparency",              &groupTransparency,   false },
	};

	static const ControlGroup RAY_TRACING_GROUPS[] = {
	{ "Opacity Micromaps", &groupOpacityMicromaps, true },
	};

	static const ControlGroup SKY_WEATHER_GROUPS[] = {
		{ "Sun & Moon",             &groupCelestial,       true },
		{ "Shadows",                &groupShadows,         false },
		{ "Volumetric Fog",         &groupVolumetrics,     false },
		{ "Sky Scattering",         &groupAtmosphereSky,   false },
		{ "Atmospheric Medium",     &groupAtmosphere,      false },
	};

	static const ControlGroup LIGHTING_GROUPS[] = {
		{ "Ray-Traced GI", &groupRTGI,        true },
		{ "World Probes",  &groupWorldProbes, true },
		{ "Reflections",   &groupReflections, false },
		{ "Local Lights",  &groupLocalLights, false },
		{ "Flashlight",    &groupFlashlight,  false },
	};

	static const ControlGroup POSTFX_GROUPS[] = {
		{ "Camera",                 &groupCamera,              false },
		{ "Exposure",               &groupToneMapping,         true },
		{ "Bloom",                  &groupBloom,               false },
		{ "Lens Flare",             &groupLensFlare,           false },
		{ "Chromatic Aberration",   &groupChromaticAberration, false },
	};

	static const ControlGroup DEBUG_GROUPS[] = {
		{ "Culling",             &groupCullingDebug, true },
		//{ "Global Illumination", &groupGIDebug,      false },
		//{ "GI Shadow Map", &groupGIShadowState, false },
		{ "Debug Draw",          &groupDebugDraw,    false },
		{ "Shading Overlay",     &groupDebugViews,   false },
	};

	struct SettingsCategoryEntry
	{
		const char* label = "";
		const ControlGroup* groups = nullptr;
		int groupCount = 0;
	};

	static void groupShaderEditor(UIContext& ui)
	{
		Profiler& profiler = *ui.profiler;
		auto& hot = ui.renderer->GetShaderHotReload();

		ImGui::Checkbox("Open Shader Editor##shader", &profiler.enableShaderEditor);

		UI::MetricTable table("ShaderState");
		if (table)
		{
			UI::metric("Tracked shaders",
				fmt::format("{}", ui.renderer->GetShaderCache().Records().size()));
			UI::metric("Watching", hot.IsWatchEnabled() ? "yes" : "no");
			UI::metric("Pending", fmt::format("{}", hot.PendingCount()));
		}
	}

	static void panelShaderWindow(UIContext& ui)
	{
		ImGui::SetNextWindowSize(ImVec2(1000.0f, 720.0f), ImGuiCond_FirstUseEver);

		UI::WindowScope window(
			"Shader Editor",
			&ui.profiler->enableShaderEditor,
			ImGuiWindowFlags_NoCollapse);

		if (!window) return;

		ShaderEditorPanel::Get().Draw(*ui.renderer);
	}

	static const ControlGroup PIPELINE_GROUPS[] = {
		{ "Shaders", &groupShaderEditor, true },
	};

	static const SettingsCategoryEntry SETTINGS_CATEGORIES[] = {
		{
			"Render",
			RENDER_GROUPS,
			IM_ARRAYSIZE(RENDER_GROUPS)
		},
		{
			"Sky & Weather",
			SKY_WEATHER_GROUPS,
			IM_ARRAYSIZE(SKY_WEATHER_GROUPS)
		},
		{
			"Scene Lighting",
			LIGHTING_GROUPS,
			IM_ARRAYSIZE(LIGHTING_GROUPS)
		},
		{
			"Ray Tracing",
			RAY_TRACING_GROUPS,
			IM_ARRAYSIZE(RAY_TRACING_GROUPS)
		},
		{
			"Camera & Post",
			POSTFX_GROUPS,
			IM_ARRAYSIZE(POSTFX_GROUPS)
		},
		{
			"Pipelines",
			PIPELINE_GROUPS,
			IM_ARRAYSIZE(PIPELINE_GROUPS)
		},
		{
			"Debug",
			DEBUG_GROUPS,
			IM_ARRAYSIZE(DEBUG_GROUPS)
		},
	};

	static_assert(
		IM_ARRAYSIZE(SETTINGS_CATEGORIES) == static_cast<int>(Editor::SettingsCategory::Count),
		"Category table count mismatch.");

	static void drawCategorySelector(Editor::SettingsCategory& selectedCategory)
	{
		UI::separatorText("Categories");

		for (int categoryIndex = 0; categoryIndex < IM_ARRAYSIZE(SETTINGS_CATEGORIES); ++categoryIndex) {
			const bool isSelected = (static_cast<int>(selectedCategory) == categoryIndex);

			if (ImGui::Selectable(SETTINGS_CATEGORIES[categoryIndex].label, isSelected)) {
				selectedCategory = (Editor::SettingsCategory)categoryIndex;
			}
		}
	}

	// =========================================================================
	// 6. Profiler sections — read-only views over Profiler / FrameStats
	// =========================================================================
	static void sectionFrame(UIContext& ui)
	{
		FrameStats& stats = *ui.stats;

		const float fps = stats.fps.Get();
		const ImVec4& fpsColor =
			(fps >= 100.0f) ? Style::GOOD :
			(fps >= 45.0f) ? Style::WARN : Style::BAD;

		{
			UI::MetricTable table("FrameTimings");
			if (table) {
				UI::metric("FPS", fmt::format("{:.1f}", fps), fpsColor);
				UI::metric("Frame (capped)", fmt::format("{:.3f} ms", stats.frameTime.Get()));
				UI::metric("Frame (true)", fmt::format("{:.3f} ms", stats.frameTimeRaw.Get()));
				UI::metric("CPU draw", fmt::format("{:.3f} ms", stats.drawTime.Get()));
				UI::metric("CPU scene", fmt::format("{:.3f} ms", stats.sceneUpdateTime.Get()));
			}
		}

		ImGui::Spacing();

		ImGui::Checkbox("Cap Framerate", &stats.capFramerate);

		{
			UI::DisabledScope disabled(!stats.capFramerate);

			struct FpsPreset { const char* label; float value; };

			static const FpsPreset presets[] = {
				{ "60",  RD::TARGET_FPS_60 },
				{ "120", RD::TARGET_FPS_120 },
				{ "144", RD::TARGET_FPS_144 },
				{ "240", RD::TARGET_FPS_240 },
			};

			const float buttonWidth = 60.0f;

			for (int i = 0; i < IM_ARRAYSIZE(presets); ++i)
			{
				if (i != 0) ImGui::SameLine();

				const bool isActive = (stats.targetFrameRate == presets[i].value);

				UI::ColorScope highlight(
					ImGuiCol_Button,
					isActive ? Style::BAR_ASYNC : ImGui::GetStyle().Colors[ImGuiCol_Button]);

				if (ImGui::Button(presets[i].label, ImVec2(buttonWidth, 0))) {
					stats.targetFrameRate = presets[i].value;
				}
			}
		}
	}

	static void sectionGpu(UIContext& ui)
	{
		Profiler& profiler = *ui.profiler;
		FrameStats& stats = *ui.stats;

		float    graphicsGpuMs = 0.0f;
		float    asyncGpuMs = 0.0f;
		//float    graphicsCpuMs = 0.0f;
		//float    asyncCpuMs    = 0.0f;
		//uint32_t graphicsCount = 0u;
		uint32_t asyncCount = 0u;

		const auto& allPassStats = profiler.GetAllPassStats();
		for (const PassTimingStats& s : allPassStats)
		{
			if (!PassRecentlyActive(s)) continue;

			const float gpu = passGpuMs(s) * s.activeRatio.Get();
			//const float cpu = s.cpuMsAverage.IsInitialized() ? s.cpuMsAverage.Get() : 0.0f;

			if (s.asyncQueueLastFrame)
			{
				asyncGpuMs += gpu;
				//asyncCpuMs += cpu;
				++asyncCount;
			}
			else
			{
				graphicsGpuMs += gpu;
				//graphicsCpuMs += cpu;
				//++graphicsCount;
			}
		}

		{
			UI::MetricTable table("GpuTimings");
			if (table) {
				UI::metric("Total", fmt::format("{:.3f} ms", stats.gpuFrameTime.Get()));
				UI::metric("Graphics queue", fmt::format("{:.3f} ms", graphicsGpuMs));

				if (asyncCount > 0u) {
					UI::metric("Async queue", fmt::format("{:.3f} ms", asyncGpuMs), Style::ACCENT);
				}
			}
		}

		// Queue split. Sums of per-pass averages, so it tracks the shape of the
		// frame rather than the wall clock total above.
		const float queueTotal = graphicsGpuMs + asyncGpuMs;
		if (queueTotal > 0.0f && asyncCount > 0u)
		{
			UI::bar(
				graphicsGpuMs / queueTotal,
				fmt::format("gfx {:.0f}%", 100.0f * graphicsGpuMs / queueTotal).c_str(),
				Style::BAR_GFX);
		}

		ImGui::Spacing();
		UI::separatorText("Device");

		const double usedMb = double(stats.vramStats.used) / (1024.0 * 1024.0);

		const double budgetMb = double(stats.vramStats.budget) / (1024.0 * 1024.0);

		const float vramFrac = (budgetMb > 0.0)
			? float(usedMb / budgetMb)
			: 0.0f;

		UI::bar(
			vramFrac,
			fmt::format(
				"{:.0f} / {:.0f} MB",
				usedMb,
				budgetMb).c_str(),
			(vramFrac > 0.9f)
			? Style::BAD
			: (vramFrac > 0.75f)
			? Style::WARN
			: Style::BAR_GFX);

		ImGui::TextWrapped("%s", stats.gpuName.c_str());
	}

	static void sectionAssets(UIContext& ui)
	{
		Profiler& profiler = *ui.profiler;

		UI::MetricTable table("AssetCounts");
		if (!table) return;

		UI::metric("Meshes", UI::formatCount(profiler.assetCounts.totalMeshCount));
		UI::metric("Materials", UI::formatCount(profiler.assetCounts.totalMaterialCount));
		UI::metric("Vertices", UI::formatCount(profiler.assetCounts.totalVertexCount));
		UI::metric("Indices", UI::formatCount(profiler.assetCounts.totalIndexCount));
	}

	static void sectionVisibility(UIContext& ui)
	{
		Profiler& profiler = *ui.profiler;

		// GPU driven rendering statistics
		const GPUStats& gpu = profiler.gpuStats;

		const uint32_t totalVisible = gpu.visibleOpaque + gpu.visibleTransparent;
		const uint32_t totalInstances = static_cast<uint32_t>(World::GetInstanceState().gpuInputs.size());

		{
			UI::MetricTable table("VisibilityCounts");
			if (table) {
				UI::metric("Visible Opaque", UI::formatCount(gpu.visibleOpaque));
				UI::metric("Visible Transparent", UI::formatCount(gpu.visibleTransparent));
				UI::metric("Shadow Casters", UI::formatCount(gpu.visibleShadowCasters));
				UI::metric("Triangles", UI::formatCount(gpu.triangleCount));
			}
		}

		if (totalInstances > 0)
		{
			const uint32_t culled = (totalInstances >= totalVisible)
				? totalInstances - totalVisible : 0u;
			const float cullRatio = float(culled) / float(totalInstances);

			ImGui::Spacing();
			UI::bar(
				cullRatio,
				fmt::format("culled {:.1f}%  ({} / {})", 100.0f * cullRatio, culled, totalInstances).c_str(),
				Style::BAR_GFX);
		}

		//ImGui::Spacing();
		//UI::separatorText("Draw Commands");

		//UI::MetricTable table("DrawCounts");
		//if (!table) return;

		//UI::metric("Opaque", UI::formatCount(gpu.opaqueDrawCount));
		//UI::metric("Transparent", UI::formatCount(gpu.transparentDrawCount));
		//UI::metric("Shadow", UI::formatCount(gpu.shadowDrawCount));
		////UI::metric("Total", UI::formatCount(
		////	gpu.opaqueDrawCount + gpu.transparentDrawCount + gpu.shadowDrawCount));
	}

	static void sectionMeshlets(UIContext& ui)
	{
		Profiler& profiler = *ui.profiler;

		const GPUStats& gpu = profiler.gpuStats;
		const uint32_t mlDrawn = gpu.meshletsDrawnEarly + gpu.meshletsDrawnLate;

		//if (gpu.meshletsSubmitted == 0u)
		//{
		//	ImGui::TextDisabled("No meshlet dispatches this frame.");
		//	return;
		//}

		//const bool bOvercount = (mlDrawn > gpu.meshletsSubmitted);

		//static uint32_t peakOvercount   = 0u;
		//static uint32_t overcountFrames = 0u;
		//static uint32_t quietFrames     = 0u;

		//constexpr uint32_t OVERCOUNT_DECAY_FRAMES = 60u;

		//if (bOvercount)
		//{
		//	peakOvercount = std::max(peakOvercount, mlDrawn - gpu.meshletsSubmitted);
		//	++overcountFrames;
		//	quietFrames = 0u;
		//}
		//else if (peakOvercount > 0u)
		//{
		//	if (++quietFrames >= OVERCOUNT_DECAY_FRAMES)
		//	{
		//		peakOvercount   = 0u;
		//		overcountFrames = 0u;
		//		quietFrames     = 0u;
		//	}
		//}

		//{
		//	UI::MetricTable table("MeshletCounts");
		//	if (table) {
		//		UI::metric("Submitted", UI::formatCount(gpu.meshletsSubmitted));

		//		if (bOvercount) {
		//			UI::metric("Drawn", UI::formatCount(mlDrawn), Style::BAD);
		//		}
		//		else {
		//			UI::metric("Drawn", UI::formatCount(mlDrawn));
		//		}

		//		UI::metric("Phase 1", UI::formatCount(gpu.meshletsDrawnEarly));
		//		UI::metric("Phase 2", UI::formatCount(gpu.meshletsDrawnLate));
		//	}
		//}
		//ImGui::Spacing();

		//if (bOvercount)
		//{
		//	ImGui::TextColored(Style::BAD, "Drawn over submitted by %u",
		//		mlDrawn - gpu.meshletsSubmitted);
		//}
		//else
		//{
		//	const float culledFrac =
		//		float(gpu.meshletsSubmitted - mlDrawn) / float(gpu.meshletsSubmitted);

		//	UI::bar(
		//		culledFrac,
		//		fmt::format("culled {:.1f}%", 100.0f * culledFrac).c_str(),
		//		Style::BAR_ASYNC);
		//}

		//{
		//	UI::MetricTable table("MeshletOvercount");
		//	if (table)
		//	{
		//		if (peakOvercount > 0u)
		//		{
		//			UI::metric("Peak over", UI::formatCount(peakOvercount),
		//				(overcountFrames > OVERCOUNT_DECAY_FRAMES) ? Style::BAD : Style::WARN);
		//			UI::metric("Frames", fmt::format("{}", overcountFrames), Style::MUTED);
		//		}
		//		else
		//		{
		//			UI::metric("Peak over", "--", Style::MUTED);
		//			UI::metric("Frames", "--", Style::MUTED);
		//		}
		//	}
		//}

		//ImGui::Spacing();
		UI::separatorText("Cull Info");
		{
			const uint64_t reasonSum =
				uint64_t(gpu.meshletsCulledFrustum) +
				uint64_t(gpu.meshletsCulledCone) +
				uint64_t(gpu.meshletsCulledHiZ);

			UI::MetricTable table("MeshletCullReasons");
			if (table) {
				UI::metric("Frustum", UI::formatCount(gpu.meshletsCulledFrustum));
				UI::metric("Cone", UI::formatCount(gpu.meshletsCulledCone));
				UI::metric("Hi-Z", UI::formatCount(gpu.meshletsCulledHiZ));
				UI::metric("Sum", UI::formatCount(reasonSum), Style::MUTED);
			}
		}

		ImGui::Spacing();
		UI::separatorText("Triangles");

		const uint32_t drawnTris = gpu.meshletTriangles;

		UI::MetricTable table("MeshletTriangles");
		if (!table) return;

		UI::metric("Submitted", fmt::format("{:.2f}M", double(gpu.triangleCount) / 1e6));
		UI::metric("Drawn", fmt::format("{:.2f}M", double(drawnTris) / 1e6),
			(drawnTris > gpu.triangleCount) ? Style::BAD : Style::MUTED);

		if (gpu.triangleCount > 0u && drawnTris <= gpu.triangleCount)
		{
			UI::metric("Reduction", fmt::format(
				"{:.1f}%", 100.0f * (1.0f - float(drawnTris) / float(gpu.triangleCount))));
		}
	}

	static void sectionPassTimings(UIContext& ui)
	{
		Profiler& profiler = *ui.profiler;

		static bool bHighlightAsync = true;
		static bool bSortByCost = false;
		static bool bShowCpu = true;

		ImGui::Checkbox("Async##passes", &bHighlightAsync);
		ImGui::SameLine();
		ImGui::Checkbox("Sort##passes", &bSortByCost);
		ImGui::SameLine();
		ImGui::Checkbox("CPU##passes", &bShowCpu);

		const auto& allPassStats = profiler.GetAllPassStats();

		// Index list so sorting never touches the profiler's own storage.
		std::array<uint32_t, RD::PASS_COUNT> order{};
		uint32_t activeCount = 0u;
		float maxGpuMs = 0.0f;

		for (uint32_t passIndex = 0; passIndex < static_cast<uint32_t>(allPassStats.size()); ++passIndex)
		{
			const PassTimingStats& passStats = allPassStats[passIndex];
			if (!PassRecentlyActive(passStats)) continue;

			order[activeCount++] = passIndex;
			maxGpuMs = std::max(maxGpuMs, passGpuMs(passStats));
		}

		if (activeCount == 0u)
		{
			ImGui::TextDisabled("No passes recorded last frame.");
			return;
		}

		if (bSortByCost)
		{
			std::sort(
				order.begin(),
				order.begin() + activeCount,
				[&allPassStats](uint32_t a, uint32_t b) {
					return passGpuMs(allPassStats[a]) > passGpuMs(allPassStats[b]);
				});
		}

		const int columnCount = bShowCpu ? 3 : 2;

		UI::TableScope table(
			"PassTimings",
			columnCount,
			ImGuiTableFlags_SizingStretchProp |
			ImGuiTableFlags_BordersInnerV |
			ImGuiTableFlags_RowBg);

		if (!table) return;

		ImGui::TableSetupColumn("Pass", ImGuiTableColumnFlags_WidthStretch, bShowCpu ? 0.45f : 0.55f);
		if (bShowCpu) {
			ImGui::TableSetupColumn("CPU", ImGuiTableColumnFlags_WidthStretch, 0.20f);
		}
		ImGui::TableSetupColumn("GPU ms", ImGuiTableColumnFlags_WidthStretch, bShowCpu ? 0.35f : 0.45f);
		ImGui::TableHeadersRow();

		for (uint32_t i = 0; i < activeCount; ++i)
		{
			const RD::Renderer_Pass passID = static_cast<RD::Renderer_Pass>(order[i]);
			const PassTimingStats& passStats = allPassStats[order[i]];

			ImGui::TableNextRow();

			if (bHighlightAsync && passStats.asyncQueueLastFrame)
			{
				ImGui::TableSetBgColor(
					ImGuiTableBgTarget_RowBg0,
					ImGui::GetColorU32(Style::ROW_ASYNC));
			}

			ImGui::TableSetColumnIndex(0);
			ImGui::TextUnformatted(profiler.GetPassName(passID));

			int column = 1;

			if (bShowCpu)
			{
				ImGui::TableSetColumnIndex(column++);
				if (passStats.cpuMsAverage.IsInitialized())
					UI::textRightAligned(fmt::format("{:.3f}", passCpuMs(passStats)).c_str(), nullptr);
				else
					UI::textRightAligned("--", &Style::MUTED);
			}

			ImGui::TableSetColumnIndex(column);
			if (passStats.gpuMsAverage.IsInitialized())
			{
				const float gpuMs = passGpuMs(passStats);
				const float fraction = (maxGpuMs > 0.0f) ? (gpuMs / maxGpuMs) : 0.0f;

				UI::bar(
					fraction,
					fmt::format("{:.3f}", gpuMs).c_str(),
					passStats.asyncQueueLastFrame ? Style::BAR_ASYNC : Style::BAR_GFX);
			}
			else
			{
				UI::textRightAligned("--", &Style::MUTED);
			}
		}
	}

	static const ControlGroup PROFILER_SECTIONS[] = {
		{ "Frame",        &sectionFrame,        true },
		{ "GPU",          &sectionGpu,          true },
		{ "Visibility",   &sectionVisibility,   false },
		{ "Culling",      &sectionMeshlets,     false },
		{ "Pass Timings", &sectionPassTimings,  true },
		{ "Asset Data",   &sectionAssets,       false },
	};

	// =========================================================================
	// 7. Panels
	// =========================================================================
	static void panelSettingsWindow(UIContext& ui)
	{
		ImGui::SetNextWindowPos(
			ImVec2(Style::WINDOW_PADDING, Style::WINDOW_PADDING), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSize(
			ImVec2(Editor::SETTINGS_SIZE_X, Editor::SETTINGS_SIZE_Y), ImGuiCond_FirstUseEver);

		UI::WindowScope window(
			"Settings",
			nullptr,
			ImGuiWindowFlags_NoCollapse);

		if (!window) return;

		static Editor::SettingsCategory selectedCategory = Editor::SettingsCategory::Render;

		{
			UI::ChildScope left("SettingsLeft", ImVec2(Style::CATEGORY_LIST_WIDTH, 0.0f), true);
			if (left) {
				drawCategorySelector(selectedCategory);
			}
		}

		ImGui::SameLine();

		{
			UI::ChildScope right("SettingsRight", ImVec2(0.0f, 0.0f), true);
			if (right)
			{
				const int categoryIndex = static_cast<int>(selectedCategory);

				if (categoryIndex >= 0 && categoryIndex < IM_ARRAYSIZE(SETTINGS_CATEGORIES))
				{
					const SettingsCategoryEntry& category = SETTINGS_CATEGORIES[categoryIndex];
					drawGroups(ui, category.groups, category.groupCount);
				}
			}
		}
	}

	static void panelProfilerWindow(UIContext& ui)
	{
		ImGuiIO& io = ImGui::GetIO();

		ImVec2 profilerPos = ImVec2(
			io.DisplaySize.x - Editor::PROFILER_SIZE_X - Style::WINDOW_PADDING,
			Style::WINDOW_PADDING
		);

		ImGui::SetNextWindowPos(profilerPos, ImGuiCond_Always);
		ImGui::SetNextWindowSize(ImVec2(Editor::PROFILER_SIZE_X, Editor::PROFILER_SIZE_Y), ImGuiCond_Always);

		UI::WindowScope window(
			"Profiler",
			nullptr,
			ImGuiWindowFlags_NoCollapse);

		if (!window) return;

		drawGroups(ui, PROFILER_SECTIONS, IM_ARRAYSIZE(PROFILER_SECTIONS));
	}

	static const PanelRegistry& getPanelRegistry()
	{
		static const PanelRegistry registry = []
			{
				PanelRegistry built;

				built.addPanel("SettingsWindow", &panelSettingsWindow,
					[](const UIContext& ui) { return ui.dbg->enableSettings != 0u; });

				built.addPanel("ProfilerWindow", &panelProfilerWindow,
					[](const UIContext& ui) { return ui.dbg->enableProfilerView != 0u; });

				built.addPanel("ShaderWindow", &panelShaderWindow,
					[](const UIContext& ui)
					{
						return ui.profiler->enableShaderEditor && ui.dbg->enableSettings != 0u;
					});

				return built;
			}();

		return registry;
	}
}

// =============================================================================
// 8. Editor
// =============================================================================
void Editor::InitImgui(
	Renderer& renderer,
	GLFWwindow* window)
{
	VkDescriptorPoolSize pool_sizes[] = { { VK_DESCRIPTOR_TYPE_SAMPLER, 1000 },
		{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1000 },
		{ VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1000 },
		{ VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1000 },
		{ VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1000 },
		{ VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1000 },
		{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1000 },
		{ VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1000 },
		{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1000 },
		{ VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1000 },
		{ VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 1000 } };

	VkDescriptorPoolCreateInfo pool_info = {};
	pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
	pool_info.maxSets = 1000;
	pool_info.poolSizeCount = static_cast<uint32_t>(std::size(pool_sizes));
	pool_info.pPoolSizes = pool_sizes;


	const auto& deviceCtx = renderer.GetDevice().GetContext();

	const auto& graphicsQ = renderer.GetDevice().GetGraphicsQueue();

	VK_CHECK(vkCreateDescriptorPool(deviceCtx.device, &pool_info, nullptr, &m_imguiPool));

	ImGui::CreateContext();

	ImGuiIO& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange; // Prevent ImGui from overriding the cursor
	io.IniFilename = nullptr; // Won't create imgui file

	ImGui_ImplGlfw_InitForVulkan(window, true);

	ImGui_ImplVulkan_InitInfo init_info = {};
	init_info.Instance = deviceCtx.instance;
	init_info.PhysicalDevice = deviceCtx.physicalDevice;
	init_info.Device = deviceCtx.device;
	init_info.Queue = graphicsQ.GetQueue();
	init_info.DescriptorPool = m_imguiPool;
	init_info.MinImageCount = 3;
	init_info.ImageCount = 3;
	init_info.UseDynamicRendering = true;

	VkFormat swapchainFormat = renderer.GetSwapchain().GetFormat();
	init_info.PipelineInfoMain.PipelineRenderingCreateInfo = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
	init_info.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
	init_info.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &swapchainFormat;

	init_info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;

	io.Fonts->AddFontDefault();
	s_monoFont = io.Fonts->AddFontFromFileTTF("res/fonts/JetBrainsMono-Regular.ttf", 15.0f);

	if (s_monoFont == nullptr)
		fmt::println(stderr, "[Editor] mono font not found, using default");

	ImGui_ImplVulkan_Init(&init_info);

	glfwSetWindowFocusCallback(window, MyWindowFocusCallback);
}

void Editor::Shutdown(Renderer& renderer)
{
	ImGui_ImplVulkan_Shutdown();
	vkDestroyDescriptorPool(renderer.GetDevice().GetContext().device, m_imguiPool, nullptr);
}

void Editor::RenderImgui(Renderer& renderer)
{
	ImGuiIO& io = ImGui::GetIO();

	ShaderEditorPanel::Get().PumpReports(renderer);

	static bool wasShaderEditorOpen = false;
	const bool isShaderEditorOpen = renderer.GetProfiler().enableShaderEditor;

	if (wasShaderEditorOpen && !isShaderEditorOpen)
		ShaderEditorPanel::Get().ClearLog();

	wasShaderEditorOpen = isShaderEditorOpen;

	if (io.WantTextInput)
		io.ConfigFlags &= ~ImGuiConfigFlags_NoKeyboard;
	else
		io.ConfigFlags |= ImGuiConfigFlags_NoKeyboard;

	ImGui_ImplGlfw_NewFrame();
	ImGui_ImplVulkan_NewFrame();
	ImGui::NewFrame();

	UIContext ui;
	ui.profiler = &renderer.GetProfiler();
	ui.stats = &renderer.GetFrameStats();
	ui.dbg = &renderer.GetRenderToggles();
	ui.renderer = &renderer;

	enforceGIMode(*ui.dbg);

	getPanelRegistry().draw(ui);

	ImGui::Render();
}